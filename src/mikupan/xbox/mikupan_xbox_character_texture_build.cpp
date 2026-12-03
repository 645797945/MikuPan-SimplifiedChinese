#include "mikupan_xbox_character_texture_build.h"

#include "mikupan_xbox_character_decode.h"
#include "mikupan_xbox_component_import.h"

extern "C"
{
#include <libavutil/mem.h>
#include <libavutil/sha.h>
}

#include <algorithm>
#include <array>
#include <cstring>
#include <fstream>
#include <limits>
#include <map>
#include <memory>
#include <span>
#include <system_error>
#include <utility>
#include <vector>

namespace MikuPan::Xbox
{
namespace
{
namespace fs = std::filesystem;
using Bytes = std::vector<std::uint8_t>;
using Digest = std::array<std::uint8_t, 32>;

constexpr std::array<std::string_view, 12> TextureSourceFiles{{
    "Media/3ddata/man/mdl/m000_miku.xpr",
    "Media/3ddata/man/mdl/m000_miku4.xpr",
    "Media/3ddata/man/mdl/m000_miku5.xpr",
    "Media/3ddata/man/mdl/m000_mikuj.xpr",
    "Media/3ddata/man/mdl/m000_spe1.xpr",
    "Media/3ddata/man/mdl/m000_spe2.xpr",
    "Media/3ddata/man/mdl/m000_spe3.xpr",
    "Media/3ddata/man/mdl/m000_spe5.xpr",
    "Media/3ddata/man/mdl/m000_spe6.xpr",
    "Media/3ddata/man/mdl/m000_miku.acs",
    "Media/3ddata/man/mdl/m000_miku2.acs",
    "Media/3ddata/man/mdl/m062_musya.mdl",
}};

constexpr std::uint32_t ExpectedBanks = 14;
constexpr std::uint32_t ExpectedBindings = 289;
constexpr std::uint32_t PackVersion = 1;
constexpr std::size_t PackHeaderBytes = 160;
constexpr std::size_t PackEntryBytes = 256;
constexpr std::size_t CatalogHeaderBytes = 24;
constexpr std::size_t CatalogRecordBytes = 64;
constexpr std::uint32_t CharacterComponent = 4;
constexpr std::uint32_t BytesType = 1;
constexpr std::uint32_t TableType = 4;
constexpr std::uint32_t SchemaVersion = 1;
constexpr std::uint32_t MipLevels = 3;
constexpr std::size_t MaximumSourceBytes = 24 * 1024 * 1024;
constexpr std::size_t MaximumPackBytes = 64 * 1024 * 1024;
constexpr std::size_t MaximumPackEntries = 512;
constexpr std::size_t MaximumMipLevels = 16;

void SetError(std::string* error, std::string_view text)
{
    if (error != nullptr)
        *error = std::string(text);
}

bool Fail(std::string& error, std::string_view text)
{
    error = std::string(text);
    return false;
}

std::uint16_t Le16(const std::uint8_t* bytes)
{
    return static_cast<std::uint16_t>(bytes[0]) |
           static_cast<std::uint16_t>(bytes[1]) << 8;
}

std::uint32_t Le32(const std::uint8_t* bytes)
{
    return std::uint32_t(bytes[0]) | std::uint32_t(bytes[1]) << 8 |
           std::uint32_t(bytes[2]) << 16 | std::uint32_t(bytes[3]) << 24;
}

std::uint64_t Le64(const std::uint8_t* bytes)
{
    return std::uint64_t(Le32(bytes)) | std::uint64_t(Le32(bytes + 4)) << 32;
}

void Store32(std::uint8_t* bytes, std::uint32_t value)
{
    bytes[0] = static_cast<std::uint8_t>(value);
    bytes[1] = static_cast<std::uint8_t>(value >> 8);
    bytes[2] = static_cast<std::uint8_t>(value >> 16);
    bytes[3] = static_cast<std::uint8_t>(value >> 24);
}

void Store64(std::uint8_t* bytes, std::uint64_t value)
{
    Store32(bytes, static_cast<std::uint32_t>(value));
    Store32(bytes + 4, static_cast<std::uint32_t>(value >> 32));
}

void Append32(Bytes& bytes, std::uint32_t value)
{
    const std::size_t offset = bytes.size();
    bytes.resize(offset + 4);
    Store32(bytes.data() + offset, value);
}

std::string Hex(const Digest& digest)
{
    constexpr char digits[] = "0123456789abcdef";
    std::string result;
    result.reserve(64);
    for (const std::uint8_t value : digest)
    {
        result.push_back(digits[value >> 4]);
        result.push_back(digits[value & 15]);
    }
    return result;
}

bool FromHex(std::string_view text, Digest& digest)
{
    if (text.size() != 64)
        return false;
    const auto nibble = [](char value) -> int {
        if (value >= '0' && value <= '9')
            return value - '0';
        if (value >= 'a' && value <= 'f')
            return value - 'a' + 10;
        return -1;
    };
    for (std::size_t i = 0; i < digest.size(); ++i)
    {
        const int high = nibble(text[2 * i]);
        const int low = nibble(text[2 * i + 1]);
        if (high < 0 || low < 0)
            return false;
        digest[i] = static_cast<std::uint8_t>(high * 16 + low);
    }
    return true;
}

class Sha256
{
public:
    Sha256() : context_(av_sha_alloc(), &av_free)
    {
        if (context_)
            ready_ = av_sha_init(context_.get(), 256) == 0;
    }

    bool Add(std::span<const std::uint8_t> bytes)
    {
        if (!ready_)
            return false;
        av_sha_update(context_.get(), bytes.data(), bytes.size());
        return true;
    }

    bool Finish(Digest& digest)
    {
        if (!ready_)
            return false;
        av_sha_final(context_.get(), digest.data());
        ready_ = false;
        return true;
    }

private:
    std::unique_ptr<AVSHA, decltype(&av_free)> context_;
    bool ready_ = false;
};

bool Hash(std::span<const std::uint8_t> bytes, Digest& digest, std::string& error)
{
    Sha256 hash;
    if (!hash.Add(bytes) || !hash.Finish(digest))
        return Fail(error, "Could not compute the SHA-256 of a character texture buffer.");
    return true;
}

bool HashPair(std::span<const std::uint8_t> first,
              std::span<const std::uint8_t> second, Digest& digest,
              std::string& error)
{
    Sha256 hash;
    if (!hash.Add(first) || !hash.Add(second) || !hash.Finish(digest))
        return Fail(error, "Could not compute the SHA-256 of a character texture chain.");
    return true;
}

std::array<std::uint8_t, 128> BuildDdsHeader(std::uint32_t width,
                                             std::uint32_t height,
                                             std::uint32_t format)
{
    std::array<std::uint8_t, 128> header{};
    std::memcpy(header.data(), "DDS ", 4);
    Store32(header.data() + 4, 124);
    Store32(header.data() + 8, 0x000a1007);
    Store32(header.data() + 12, height);
    Store32(header.data() + 16, width);
    Store32(header.data() + 20, width * height);
    Store32(header.data() + 24, 0);
    Store32(header.data() + 28, MipLevels);
    Store32(header.data() + 76, 32);
    Store32(header.data() + 80, 4);
    std::memcpy(header.data() + 84, format == CharacterTextureFormatBC2 ? "DXT3" : "DXT5", 4);
    Store32(header.data() + 108, 0x00401008);
    return header;
}

std::uint32_t CatalogFormat(std::uint32_t xbox_format)
{
    return xbox_format == CharacterTextureFormatBC2 ? CharacterTextureCatalogBC2
                                                    : CharacterTextureCatalogBC3;
}

bool IsPowerOfTwo(std::uint32_t value)
{
    return value != 0 && (value & (value - 1)) == 0;
}

struct BuiltTexture
{
    std::uint32_t width = 0;
    std::uint32_t height = 0;
    std::uint32_t format = 0;
    std::uint32_t native_bytes = 0;
    std::vector<std::uint8_t> rgba;
};

struct Resource
{
    std::uint32_t kind = 0;
    std::uint32_t start = 0;
    std::uint32_t format_word = 0;
    std::uint32_t size_word = 0;
};

bool ParseXpr(std::span<const std::uint8_t> data,
              std::map<std::string, BuiltTexture>& textures,
              std::uint32_t& bindings, std::string& error)
{
    if (data.size() < 12 || std::memcmp(data.data(), "XPR0", 4) != 0)
        return Fail(error, "An Xbox character texture bank does not start with XPR0.");
    const std::uint32_t total = Le32(data.data() + 4);
    const std::uint32_t header = Le32(data.data() + 8);
    if (total != data.size() || header < 12 || header > total)
        return Fail(error, "An Xbox character texture bank has an invalid XPR header.");

    std::vector<Resource> resources;
    std::size_t at = 12;
    bool terminated = false;
    while (at + 4 <= header)
    {
        const std::uint32_t common = Le32(data.data() + at);
        if (common == 0xffffffffu)
        {
            terminated = true;
            break;
        }
        const std::uint32_t kind = (common >> 16) & 7;
        const std::size_t size = kind == 4 || kind == 5 ? 20 : 12;
        if (at + size > header)
            return Fail(error, "An Xbox character texture resource header overflows its XPR.");
        Resource resource;
        resource.kind = kind;
        resource.start = Le32(data.data() + at + 4);
        if (kind == 4)
        {
            resource.format_word = Le32(data.data() + at + 12);
            resource.size_word = Le32(data.data() + at + 16);
        }
        resources.push_back(resource);
        at += size;
    }
    if (!terminated)
        return Fail(error, "An Xbox character texture bank has no XPR terminator.");

    for (const Resource& resource : resources)
    {
        if (resource.kind != 4)
            continue;
        ++bindings;
        const std::uint32_t format = (resource.format_word >> 8) & 0xff;
        const std::uint32_t levels = (resource.format_word >> 16) & 15;
        const std::uint32_t width = 1u << ((resource.format_word >> 20) & 15);
        const std::uint32_t height = 1u << ((resource.format_word >> 24) & 15);
        if ((format != CharacterTextureFormatBC2 && format != CharacterTextureFormatBC3) ||
            ((resource.format_word >> 4) & 15) != 2 || resource.size_word != 0)
            return Fail(error, "An Xbox character texture uses an unsupported XPR format word.");
        if (width > 4096 || height > 4096 || levels == 0 || levels > MaximumMipLevels ||
            levels > CharacterTextureFullMipCount(width, height))
            return Fail(error, "An Xbox character texture has invalid XPR dimensions or mip count.");

        std::uint64_t native = 0;
        for (std::uint32_t level = 0; level < levels; ++level)
        {
            const std::uint32_t level_width = std::max(width >> level, 1u);
            const std::uint32_t level_height = std::max(height >> level, 1u);
            native += CharacterTextureLevelBytes(format, level_width, level_height);
        }
        const std::uint64_t offset = std::uint64_t(header) + resource.start;
        if (native == 0 || native > std::numeric_limits<std::uint32_t>::max() ||
            offset > data.size() || native > data.size() - offset)
            return Fail(error, "An Xbox character texture chain overflows its XPR bank.");

        const auto source_data = data.subspan(static_cast<std::size_t>(offset),
                                              static_cast<std::size_t>(native));
        CharacterTextureSource source;
        source.format = format;
        source.width = width;
        source.height = height;
        source.mip_levels = levels;
        source.data = source_data;
        CharacterTexture decoded;
        if (!DecodeCharacterTexture(source, false, decoded, error))
            return false;
        if (decoded.width != width || decoded.height != height ||
            decoded.format != format || decoded.levels.size() != levels ||
            decoded.native_bytes != native)
            return Fail(error, "An Xbox character texture decoder returned mismatched metadata.");

        const auto dds_header = BuildDdsHeader(width, height, format);
        Digest digest{};
        if (!HashPair(dds_header, source_data, digest, error))
            return false;
        const std::string key = Hex(digest);

        Bytes rgba;
        rgba.reserve(decoded.rgba_bytes);
        for (const CharacterTextureMipLevel& level : decoded.levels)
            rgba.insert(rgba.end(), level.rgba.begin(), level.rgba.end());
        if (rgba.size() != decoded.rgba_bytes)
            return Fail(error, "An Xbox character texture decoder returned an invalid RGBA chain.");

        const auto found = textures.find(key);
        if (found == textures.end())
        {
            BuiltTexture built;
            built.width = width;
            built.height = height;
            built.format = format;
            built.native_bytes = static_cast<std::uint32_t>(native);
            built.rgba = std::move(rgba);
            textures.emplace(key, std::move(built));
        }
        else
        {
            const BuiltTexture& existing = found->second;
            if (existing.width != width || existing.height != height ||
                existing.format != format || existing.native_bytes != native ||
                existing.rgba != rgba)
                return Fail(error, "An Xbox character texture content id has conflicting chains.");
        }
    }
    return true;
}

bool ProcessSource(std::span<const std::uint8_t> data,
                   std::map<std::string, BuiltTexture>& textures,
                   std::uint32_t& banks, std::uint32_t& bindings,
                   std::string& error)
{
    if (data.size() >= 4 && std::memcmp(data.data(), "XPR0", 4) == 0)
    {
        ++banks;
        return ParseXpr(data, textures, bindings, error);
    }
    if (data.size() < 16)
        return Fail(error, "An Xbox character texture source package is truncated.");
    const std::uint32_t count = Le32(data.data());
    if (count == 0 || count > 128)
        return Fail(error, "An Xbox character texture source package has an invalid part count.");
    std::size_t at = 16;
    for (std::uint32_t i = 0; i < count; ++i)
    {
        if (at > data.size() || data.size() - at < 16)
            return Fail(error, "An Xbox character texture source package part header overflows.");
        const std::uint32_t length = Le32(data.data() + at);
        if (length == 0 || (length & 15) != 0 || length > data.size() - at - 16)
            return Fail(error, "An Xbox character texture source package part is invalid.");
        const auto part = data.subspan(at + 16, length);
        if (part.size() >= 4 && std::memcmp(part.data(), "XPR0", 4) == 0)
        {
            ++banks;
            if (!ParseXpr(part, textures, bindings, error))
                return false;
        }
        at += 16 + std::size_t(length);
    }
    return true;
}

bool ReadFile(const fs::path& path, Bytes& bytes, std::size_t maximum,
              std::string& error)
{
    std::ifstream file(path, std::ios::binary | std::ios::ate);
    const std::streamoff length = file.tellg();
    if (length < 0 || static_cast<std::uintmax_t>(length) > maximum)
        return Fail(error, "Could not read the character texture cache file.");
    bytes.resize(static_cast<std::size_t>(length));
    file.seekg(0);
    if (!file.read(reinterpret_cast<char*>(bytes.data()), length) ||
        file.peek() != std::char_traits<char>::eof())
        return Fail(error, "Could not read the character texture cache file.");
    return true;
}

struct PackItem
{
    std::string name;
    std::uint32_t kind = 0;
    std::uint32_t width = 0;
    std::uint32_t height = 0;
    std::uint32_t count = 0;
    const Bytes* data = nullptr;
};

bool BuildPack(const std::map<std::string, BuiltTexture>& textures,
               Bytes& catalog, Bytes& pack, std::string& error)
{
    catalog.clear();
    catalog.reserve(CatalogHeaderBytes + textures.size() * CatalogRecordBytes);
    catalog.insert(catalog.end(), {'X', 'B', 'T', 'E', 'X', '0', '1', '\0'});
    Append32(catalog, 1);
    Append32(catalog, static_cast<std::uint32_t>(textures.size()));
    Append32(catalog, static_cast<std::uint32_t>(CatalogRecordBytes));
    Append32(catalog, 0);
    std::uint32_t number = 0;
    for (const auto& [key, texture] : textures)
    {
        ++number;
        Digest digest{};
        if (!FromHex(key, digest))
            return Fail(error, "A character texture content id is invalid.");
        Append32(catalog, number);
        catalog.push_back(static_cast<std::uint8_t>(texture.width));
        catalog.push_back(static_cast<std::uint8_t>(texture.width >> 8));
        catalog.push_back(static_cast<std::uint8_t>(texture.height));
        catalog.push_back(static_cast<std::uint8_t>(texture.height >> 8));
        Append32(catalog, CatalogFormat(texture.format));
        Append32(catalog, MipLevels);
        Append32(catalog, texture.native_bytes);
        Append32(catalog, static_cast<std::uint32_t>(texture.rgba.size()));
        catalog.insert(catalog.end(), digest.begin(), digest.end());
        catalog.insert(catalog.end(), 8, 0);
    }

    std::vector<PackItem> items;
    items.reserve(textures.size() + 1);
    for (const auto& [key, texture] : textures)
    {
        PackItem item;
        item.name = "characters/texture/" + key + "/rgba.bin";
        item.kind = BytesType;
        item.width = texture.width;
        item.height = texture.height;
        item.count = MipLevels;
        item.data = &texture.rgba;
        items.push_back(std::move(item));
    }
    PackItem catalog_item;
    catalog_item.name = "characters/textures.bin";
    catalog_item.kind = TableType;
    catalog_item.count = static_cast<std::uint32_t>(textures.size());
    catalog_item.data = &catalog;
    items.push_back(std::move(catalog_item));
    std::sort(items.begin(), items.end(),
              [](const PackItem& first, const PackItem& second) {
                  return first.name < second.name;
              });

    std::uint64_t total = PackHeaderBytes + items.size() * PackEntryBytes;
    for (const PackItem& item : items)
        total += item.data->size();
    if (total > MaximumPackBytes || items.size() > MaximumPackEntries)
        return Fail(error, "The character texture cache exceeds its size limit.");

    Bytes header(PackHeaderBytes, 0);
    std::memcpy(header.data(), "MPSXBOX\0", 8);
    Store32(header.data() + 8, PackVersion);
    Store32(header.data() + 12, static_cast<std::uint32_t>(PackEntryBytes));
    Store64(header.data() + 16, total);
    Store64(header.data() + 24, PackHeaderBytes);
    Store64(header.data() + 32, items.size());

    Bytes table(items.size() * PackEntryBytes, 0);
    std::uint64_t offset = PackHeaderBytes + table.size();
    for (std::size_t i = 0; i < items.size(); ++i)
    {
        const PackItem& item = items[i];
        if (item.name.size() >= 160)
            return Fail(error, "A character texture cache key is too long.");
        std::uint8_t* record = table.data() + i * PackEntryBytes;
        std::memcpy(record, item.name.data(), item.name.size());
        Store32(record + 160, CharacterComponent);
        Store32(record + 164, item.kind);
        Store32(record + 168, 0);
        Store32(record + 172, 0);
        Store64(record + 176, offset);
        Store64(record + 184, item.data->size());
        Store64(record + 192, item.data->size());
        Digest digest{};
        if (!Hash(*item.data, digest, error))
            return false;
        std::memcpy(record + 200, digest.data(), digest.size());
        Store32(record + 232, item.width);
        Store32(record + 236, item.height);
        Store32(record + 240, item.count);
        Store32(record + 244, SchemaVersion);
        offset += item.data->size();
    }
    if (offset != total)
        return Fail(error, "The character texture cache size does not match its directory.");
    Digest directory{};
    if (!Hash(table, directory, error))
        return false;
    std::memcpy(header.data() + 40, directory.data(), directory.size());

    pack = std::move(header);
    pack.reserve(static_cast<std::size_t>(total));
    pack.insert(pack.end(), table.begin(), table.end());
    for (const PackItem& item : items)
        pack.insert(pack.end(), item.data->begin(), item.data->end());
    if (pack.size() != total)
        return Fail(error, "The character texture cache size does not match its directory.");
    return true;
}

struct CacheEntry
{
    std::string name;
    std::uint32_t kind = 0;
    std::uint32_t width = 0;
    std::uint32_t height = 0;
    std::uint32_t count = 0;
    std::uint64_t offset = 0;
    std::uint64_t size = 0;
    Digest digest{};
};

struct CatalogEntry
{
    Digest digest{};
    std::uint32_t width = 0;
    std::uint32_t height = 0;
    std::uint32_t catalog_format = 0;
    std::uint32_t native_bytes = 0;
    std::uint32_t rgba_bytes = 0;
};

bool ValidatePack(std::span<const std::uint8_t> bytes,
                  CharacterTextureBuildStats& stats, std::string& error)
{
    if (bytes.size() < PackHeaderBytes || bytes.size() > MaximumPackBytes ||
        std::memcmp(bytes.data(), "MPSXBOX\0", 8) != 0 ||
        Le32(bytes.data() + 8) != PackVersion ||
        Le32(bytes.data() + 12) != PackEntryBytes ||
        Le64(bytes.data() + 16) != bytes.size() ||
        Le64(bytes.data() + 24) != PackHeaderBytes)
        return Fail(error, "The character texture cache header is invalid.");
    const std::uint64_t count64 = Le64(bytes.data() + 32);
    if (count64 == 0 || count64 > MaximumPackEntries)
        return Fail(error, "The character texture cache entry count is invalid.");
    const std::size_t count = static_cast<std::size_t>(count64);
    if (count > (bytes.size() - PackHeaderBytes) / PackEntryBytes)
        return Fail(error, "The character texture cache directory overflows.");
    const std::size_t table_size = count * PackEntryBytes;
    const auto table = bytes.subspan(PackHeaderBytes, table_size);
    Digest directory{};
    if (!Hash(table, directory, error))
        return false;
    if (std::memcmp(directory.data(), bytes.data() + 40, directory.size()) != 0)
        return Fail(error, "The character texture cache directory hash is invalid.");

    std::vector<CacheEntry> entries;
    entries.reserve(count);
    std::uint64_t expected_offset = PackHeaderBytes + table_size;
    std::string previous;
    for (std::size_t i = 0; i < count; ++i)
    {
        const std::uint8_t* record = table.data() + i * PackEntryBytes;
        const std::uint8_t* end = std::find(record, record + 160, '\0');
        if (end == record || end == record + 160)
            return Fail(error, "A character texture cache key is invalid.");
        CacheEntry entry;
        entry.name.assign(reinterpret_cast<const char*>(record),
                          static_cast<std::size_t>(end - record));
        if (!previous.empty() && entry.name <= previous)
            return Fail(error, "The character texture cache keys are not strictly ordered.");
        previous = entry.name;
        entry.kind = Le32(record + 164);
        entry.offset = Le64(record + 176);
        entry.size = Le64(record + 184);
        const std::uint64_t decoded = Le64(record + 192);
        entry.width = Le32(record + 232);
        entry.height = Le32(record + 236);
        entry.count = Le32(record + 240);
        std::memcpy(entry.digest.data(), record + 200, entry.digest.size());
        if (Le32(record + 160) != CharacterComponent || Le32(record + 168) != 0 ||
            Le32(record + 172) != 0 || Le32(record + 244) != SchemaVersion ||
            entry.offset != expected_offset || entry.size == 0 ||
            entry.size != decoded || entry.size > bytes.size() - entry.offset ||
            std::any_of(record + 248, record + 256,
                        [](std::uint8_t value) { return value != 0; }))
            return Fail(error, "A character texture cache directory entry is invalid.");
        Digest body{};
        if (!Hash(bytes.subspan(static_cast<std::size_t>(entry.offset),
                                static_cast<std::size_t>(entry.size)),
                  body, error))
            return false;
        if (std::memcmp(body.data(), entry.digest.data(), body.size()) != 0)
            return Fail(error, "A character texture cache payload failed its SHA-256 check.");
        expected_offset += entry.size;
        entries.push_back(std::move(entry));
    }
    if (expected_offset != bytes.size())
        return Fail(error, "The character texture cache has trailing or unreferenced bytes.");

    const auto catalog_entry = std::find_if(entries.begin(), entries.end(),
        [](const CacheEntry& entry) { return entry.name == "characters/textures.bin"; });
    if (catalog_entry == entries.end() || catalog_entry->kind != TableType ||
        catalog_entry->width != 0 || catalog_entry->height != 0 ||
        catalog_entry->count != CharacterTextureRuntimeTextureCount ||
        catalog_entry->size != 11288)
        return Fail(error, "The character texture catalog entry is invalid.");

    const auto catalog = bytes.subspan(static_cast<std::size_t>(catalog_entry->offset),
                                       static_cast<std::size_t>(catalog_entry->size));
    if (catalog.size() < CatalogHeaderBytes ||
        std::memcmp(catalog.data(), "XBTEX01\0", 8) != 0 ||
        Le32(catalog.data() + 8) != 1 ||
        Le32(catalog.data() + 12) != CharacterTextureRuntimeTextureCount ||
        Le32(catalog.data() + 16) != CatalogRecordBytes ||
        Le32(catalog.data() + 20) != 0 ||
        catalog.size() != CatalogHeaderBytes +
                             std::size_t(CharacterTextureRuntimeTextureCount) *
                                 CatalogRecordBytes)
        return Fail(error, "The character texture catalog header is invalid.");

    std::vector<CatalogEntry> catalog_entries;
    catalog_entries.reserve(CharacterTextureRuntimeTextureCount);
    Digest previous_digest{};
    for (std::uint32_t i = 0; i < CharacterTextureRuntimeTextureCount; ++i)
    {
        const std::uint8_t* record = catalog.data() + CatalogHeaderBytes +
                                     i * CatalogRecordBytes;
        CatalogEntry entry;
        if (Le32(record) != i + 1)
            return Fail(error, "A character texture catalog index is invalid.");
        entry.width = Le16(record + 4);
        entry.height = Le16(record + 6);
        entry.catalog_format = Le32(record + 8);
        const std::uint32_t levels = Le32(record + 12);
        entry.native_bytes = Le32(record + 16);
        entry.rgba_bytes = Le32(record + 20);
        std::memcpy(entry.digest.data(), record + 24, entry.digest.size());
        if (entry.width < 4 || entry.height < 4 || entry.width > 4096 ||
            entry.height > 4096 || !IsPowerOfTwo(entry.width) ||
            !IsPowerOfTwo(entry.height) ||
            (entry.catalog_format != CharacterTextureCatalogBC2 &&
             entry.catalog_format != CharacterTextureCatalogBC3) ||
            levels != MipLevels ||
            std::any_of(record + 56, record + 64,
                        [](std::uint8_t value) { return value != 0; }))
            return Fail(error, "A character texture catalog record is invalid.");
        if (i != 0 && std::memcmp(previous_digest.data(), entry.digest.data(),
                                  entry.digest.size()) >= 0)
            return Fail(error, "The character texture catalog is not content-id ordered.");
        previous_digest = entry.digest;

        const std::uint32_t format =
            CharacterTextureFormatFromCatalogCode(entry.catalog_format);
        std::uint32_t native = 0;
        std::uint32_t rgba = 0;
        for (std::uint32_t level = 0; level < levels; ++level)
        {
            const std::uint32_t level_width = std::max(entry.width >> level, 1u);
            const std::uint32_t level_height = std::max(entry.height >> level, 1u);
            native += CharacterTextureLevelBytes(format, level_width, level_height);
            rgba += level_width * level_height * 4;
        }
        if (entry.native_bytes != native || entry.rgba_bytes != rgba)
            return Fail(error, "A character texture catalog mip-chain size is invalid.");
        catalog_entries.push_back(entry);
    }

    Digest catalog_hash{};
    if (!Hash(catalog, catalog_hash, error))
        return false;
    const std::string catalog_hex = Hex(catalog_hash);
    if (catalog_hex != CharacterTextureCatalogSha256)
        return Fail(error, "The character texture catalog does not match the prepared source set.");
    const std::uint32_t stamp =
        std::uint32_t(catalog_hash[0]) | std::uint32_t(catalog_hash[1]) << 8 |
        std::uint32_t(catalog_hash[2]) << 16 | std::uint32_t(catalog_hash[3]) << 24;
    if (stamp != CharacterTextureRuntimeCatalogStamp)
        return Fail(error, "The character texture catalog stamp is invalid.");

    std::map<Digest, std::size_t> catalog_by_digest;
    for (std::size_t i = 0; i < catalog_entries.size(); ++i)
        catalog_by_digest.emplace(catalog_entries[i].digest, i);

    std::vector<bool> seen(catalog_entries.size(), false);
    std::size_t texture_entries = 0;
    for (const CacheEntry& entry : entries)
    {
        if (entry.name == "characters/textures.bin")
            continue;
        constexpr std::string_view prefix = "characters/texture/";
        constexpr std::string_view suffix = "/rgba.bin";
        if (entry.name.size() != prefix.size() + 64 + suffix.size() ||
            entry.name.compare(0, prefix.size(), prefix) != 0 ||
            entry.name.compare(entry.name.size() - suffix.size(), suffix.size(), suffix) != 0)
            return Fail(error, "A character texture cache key is not a canonical RGBA chain key.");
        Digest digest{};
        if (!FromHex(std::string_view(entry.name).substr(prefix.size(), 64), digest))
            return Fail(error, "A character texture cache key has a non-canonical content id.");
        const auto found = catalog_by_digest.find(digest);
        if (found == catalog_by_digest.end() || seen[found->second])
            return Fail(error, "A character texture cache key does not match the catalog.");
        if (entry.kind != BytesType || entry.width != catalog_entries[found->second].width ||
            entry.height != catalog_entries[found->second].height ||
            entry.count != MipLevels ||
            entry.size != catalog_entries[found->second].rgba_bytes)
            return Fail(error, "A character texture RGBA entry does not match its catalog record.");
        seen[found->second] = true;
        ++texture_entries;
    }
    if (texture_entries != catalog_entries.size() ||
        std::any_of(seen.begin(), seen.end(), [](bool value) { return !value; }))
        return Fail(error, "The character texture cache does not contain every catalog RGBA chain.");

    std::uint32_t native_bytes = 0;
    std::uint64_t rgba_bytes = 0;
    std::uint32_t levels = 0;
    for (const CatalogEntry& entry : catalog_entries)
    {
        native_bytes += entry.native_bytes;
        rgba_bytes += entry.rgba_bytes;
        levels += MipLevels;
    }
    if (catalog_entries.size() != CharacterTextureRuntimeTextureCount ||
        levels != CharacterTextureRuntimeMipLevelCount ||
        native_bytes != CharacterTextureRuntimeNativeBytes ||
        rgba_bytes != CharacterTextureRuntimeRgbaBytes ||
        bytes.size() != CharacterTextureRuntimeCacheBytes)
        return Fail(error, "The character texture cache does not match the prepared size totals.");

    stats.texture_count = static_cast<std::uint32_t>(catalog_entries.size());
    stats.mip_levels = levels;
    stats.native_bytes = native_bytes;
    stats.rgba_bytes = static_cast<std::uint32_t>(rgba_bytes);
    stats.catalog_bytes = static_cast<std::uint32_t>(catalog.size());
    stats.catalog_stamp = stamp;
    stats.cache_bytes = bytes.size();
    return true;
}

} // namespace

std::filesystem::path CharacterTextureRuntimeCachePath(
    const std::filesystem::path& binary)
{
    return binary / fs::path(std::string(CharacterTextureRuntimeCacheRelativePath));
}

CharacterTextureBuildResult PrepareCharacterTextureRuntimeCache(
    const std::filesystem::path& binary, CharacterTextureBuildStats* stats,
    std::string* error)
{
    if (stats != nullptr)
        *stats = {};
    if (error != nullptr)
        error->clear();

    const fs::path cache_path = CharacterTextureRuntimeCachePath(binary);
    std::error_code exists_error;
    if (fs::exists(cache_path, exists_error) && !exists_error)
    {
        CharacterTextureBuildStats cached_stats;
        std::string cached_error;
        if (ValidateCharacterTextureRuntimeCache(binary, &cached_stats, &cached_error))
        {
            if (stats != nullptr)
                *stats = cached_stats;
            return CharacterTextureBuildResult::Cached;
        }
    }

    const fs::path source_cache = binary / fs::path(
        std::string(CharacterTextureSourceCacheRelativePath));
    std::string source_error;
    const ComponentImportResult import_result = PrepareCharacterModelSources(
        binary, source_cache, &source_error);
    switch (import_result)
    {
        case ComponentImportResult::NoSource:
            SetError(error, source_error.empty()
                                ? "No Japanese Xbox character texture source was found."
                                : source_error);
            return CharacterTextureBuildResult::NoSource;
        case ComponentImportResult::InvalidSource:
            SetError(error, source_error.empty()
                                ? "The Japanese Xbox character texture sources are invalid."
                                : source_error);
            return CharacterTextureBuildResult::InvalidSource;
        case ComponentImportResult::WriteFailed:
            SetError(error, source_error.empty()
                                ? "Could not prepare the Japanese Xbox character sources."
                                : source_error);
            return CharacterTextureBuildResult::WriteFailed;
        case ComponentImportResult::Cached:
        case ComponentImportResult::Imported:
            break;
    }

    NotifyCachePreparationStarted();
    std::map<std::string, BuiltTexture> textures;
    std::uint32_t banks = 0;
    std::uint32_t bindings = 0;
    for (const std::string_view relative_path : TextureSourceFiles)
    {
        auto source = ReadCharacterModelSource(binary, source_cache, relative_path);
        if (!source)
        {
            SetError(error,
                     "A verified Japanese Xbox character texture source failed revalidation: " +
                         std::string(relative_path));
            return CharacterTextureBuildResult::InvalidSource;
        }
        std::string parse_error;
        if (!ProcessSource(*source, textures, banks, bindings, parse_error))
        {
            SetError(error, std::string(relative_path) + ": " + parse_error);
            return CharacterTextureBuildResult::InvalidSource;
        }
    }
    if (banks != ExpectedBanks || bindings != ExpectedBindings ||
        textures.size() != CharacterTextureRuntimeTextureCount)
    {
        SetError(error, "The decoded Xbox character texture banks do not match the prepared contract.");
        return CharacterTextureBuildResult::InvalidSource;
    }

    std::uint32_t native_bytes = 0;
    std::uint64_t rgba_bytes = 0;
    std::uint32_t levels = 0;
    for (const auto& [key, texture] : textures)
    {
        native_bytes += texture.native_bytes;
        rgba_bytes += texture.rgba.size();
        levels += MipLevels;
    }
    if (levels != CharacterTextureRuntimeMipLevelCount ||
        native_bytes != CharacterTextureRuntimeNativeBytes ||
        rgba_bytes != CharacterTextureRuntimeRgbaBytes)
    {
        SetError(error, "The decoded Xbox character texture chains do not match the prepared size totals.");
        return CharacterTextureBuildResult::InvalidSource;
    }

    Bytes catalog;
    Bytes pack;
    std::string build_error;
    if (!BuildPack(textures, catalog, pack, build_error))
    {
        SetError(error, build_error);
        return CharacterTextureBuildResult::InvalidSource;
    }
    if (catalog.size() != 11288 || pack.size() != CharacterTextureRuntimeCacheBytes)
    {
        SetError(error, "The generated character texture cache does not match the prepared contract.");
        return CharacterTextureBuildResult::InvalidSource;
    }

    CharacterTextureBuildStats built_stats;
    std::string validation_error;
    if (!ValidatePack(pack, built_stats, validation_error))
    {
        SetError(error, "The generated character texture cache failed its internal validation: " +
                            validation_error);
        return CharacterTextureBuildResult::InvalidSource;
    }
    if (!WritePreparedComponentCacheFile(binary, cache_path, pack, error))
        return CharacterTextureBuildResult::WriteFailed;

    CharacterTextureBuildStats installed_stats;
    std::string installed_error;
    if (!ValidateCharacterTextureRuntimeCache(binary, &installed_stats, &installed_error))
    {
        SetError(error, "The installed character texture cache failed validation: " +
                            installed_error);
        return CharacterTextureBuildResult::WriteFailed;
    }
    if (stats != nullptr)
        *stats = installed_stats;
    return CharacterTextureBuildResult::Built;
}

bool ValidateCharacterTextureRuntimeCache(
    const std::filesystem::path& binary, CharacterTextureBuildStats* stats,
    std::string* error)
{
    if (stats != nullptr)
        *stats = {};
    if (error != nullptr)
        error->clear();
    Bytes bytes;
    std::string read_error;
    if (!ReadFile(CharacterTextureRuntimeCachePath(binary), bytes, MaximumPackBytes,
                  read_error))
    {
        SetError(error, read_error);
        return false;
    }
    CharacterTextureBuildStats parsed;
    std::string validation_error;
    if (!ValidatePack(bytes, parsed, validation_error))
    {
        SetError(error, validation_error);
        return false;
    }
    if (stats != nullptr)
        *stats = parsed;
    return true;
}
} // namespace MikuPan::Xbox
