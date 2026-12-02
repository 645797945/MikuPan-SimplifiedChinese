#include "mikupan_xdvdfs.h"

#include <algorithm>
#include <array>
#include <limits>
#include <unordered_set>
#include <utility>

namespace MikuPan::Xbox
{
namespace
{
constexpr std::uint64_t SectorSize = 2048;
constexpr std::uint64_t VolumeDescriptorOffset = 32 * SectorSize;
constexpr std::string_view Signature = "MICROSOFT*XBOX*MEDIA";
// An extracted XISO starts at zero. Full-disc dumps can retain a video partition.
constexpr std::array<std::uint64_t, 4> PartitionOffsets = {0, 0xFD90000, 0x2080000, 0x18300000};
constexpr std::size_t DirectoryRecordHeaderSize = 14;
constexpr std::size_t MaxDirectorySize = 16 * 1024 * 1024;
constexpr std::size_t MaxTotalDirectorySize = 64 * 1024 * 1024;
constexpr std::size_t MaxEntries = 65536;
constexpr std::size_t MaxPathSize = 1024;
constexpr unsigned MaxDepth = 32;
constexpr std::uint8_t DirectoryAttribute = 0x10;

std::uint16_t read_u16(const std::uint8_t* bytes)
{
    return std::uint16_t(bytes[0]) | (std::uint16_t(bytes[1]) << 8);
}

std::uint32_t read_u32(const std::uint8_t* bytes)
{
    return std::uint32_t(bytes[0]) | (std::uint32_t(bytes[1]) << 8) |
           (std::uint32_t(bytes[2]) << 16) | (std::uint32_t(bytes[3]) << 24);
}

bool valid_name(std::string_view name)
{
    return !name.empty() && name != "." && name != ".." &&
           std::all_of(name.begin(), name.end(), [](unsigned char byte) {
               return byte >= 0x20 && byte <= 0x7e && byte != '/' && byte != '\\' && byte != ':';
           });
}

std::string lowercase(std::string_view name)
{
    std::string result(name);
    for (char& byte : result)
    {
        if (byte >= 'A' && byte <= 'Z')
            byte += 'a' - 'A';
    }
    return result;
}

bool valid_path(std::string_view path)
{
    if (path.empty() || path.size() > MaxPathSize || path.back() == '/')
        return false;

    std::size_t separator = path.find('/');
    while (separator != std::string_view::npos)
    {
        if (!valid_name(path.substr(0, separator)))
            return false;
        path.remove_prefix(separator + 1);
        separator = path.find('/');
    }
    return valid_name(path);
}
}// namespace

Xdvdfs::Xdvdfs(const std::filesystem::path& image)
    : m_image(image, std::ios::binary | std::ios::ate)
{
    const std::streamoff image_size = m_image.tellg();
    if (image_size < 0)
        return;
    m_image_size = static_cast<std::uint64_t>(image_size);

    std::array<std::uint8_t, SectorSize> descriptor;
    for (const std::uint64_t partition_offset : PartitionOffsets)
    {
        if (!read_at(partition_offset + VolumeDescriptorOffset, descriptor) ||
            !std::equal(Signature.begin(), Signature.end(), descriptor.begin()) ||
            !std::equal(Signature.begin(), Signature.end(), descriptor.end() - Signature.size()))
            continue;

        const Extent root = {partition_offset + read_u32(descriptor.data() + 20) * SectorSize,
                             read_u32(descriptor.data() + 24)};
        if (index_partition(partition_offset, root))
        {
            m_valid = true;
            return;
        }
        m_files.clear();
    }
}

bool Xdvdfs::contains(std::uint64_t offset, std::uint64_t size) const
{
    return offset <= m_image_size && size <= m_image_size - offset;
}

bool Xdvdfs::read_at(std::uint64_t offset, std::span<std::uint8_t> data)
{
    if (!contains(offset, data.size()) || data.size() > std::numeric_limits<std::streamsize>::max())
        return false;
    if (data.empty())
        return true;

    m_image.clear();
    m_image.seekg(static_cast<std::streamoff>(offset));
    return static_cast<bool>(
        m_image.read(reinterpret_cast<char*>(data.data()), static_cast<std::streamsize>(data.size())));
}

bool Xdvdfs::index_partition(std::uint64_t partition_offset, Extent root)
{
    struct Directory
    {
        std::string prefix;
        Extent extent;
        unsigned depth;
    };

    std::vector<Directory> pending_directories = {{"", root, 0}};
    std::unordered_set<std::uint64_t> visited_directories;
    std::size_t directory_bytes = 0;
    std::size_t entries = 0;

    while (!pending_directories.empty())
    {
        Directory directory = std::move(pending_directories.back());
        pending_directories.pop_back();
        if (!contains(directory.extent.offset, directory.extent.size))
            return false;
        if (directory.extent.size == 0)
            continue;
        if (directory.depth > MaxDepth || directory.extent.size > MaxDirectorySize ||
            directory.extent.size > MaxTotalDirectorySize - directory_bytes ||
            !visited_directories.insert(directory.extent.offset).second)
            return false;
        directory_bytes += directory.extent.size;

        std::vector<std::uint8_t> table(directory.extent.size);
        if (!read_at(directory.extent.offset, table))
            return false;

        // Child links are four-byte offsets. Claim the full record so links into
        // a name or a visited record cannot be parsed as new nodes.
        std::vector<bool> claimed((table.size() + 3) / 4);
        std::vector<std::size_t> pending_nodes = {0};
        std::unordered_set<std::string> names;
        while (!pending_nodes.empty())
        {
            const std::size_t offset = pending_nodes.back();
            pending_nodes.pop_back();
            if (++entries > MaxEntries || offset > table.size() ||
                table.size() - offset < DirectoryRecordHeaderSize)
                return false;

            const auto* record = table.data() + offset;
            const std::size_t name_size = record[13];
            const std::size_t record_size = DirectoryRecordHeaderSize + name_size;
            if (record_size > table.size() - offset)
                return false;
            const auto first_slot = claimed.begin() + offset / 4;
            const auto last_slot = first_slot + (record_size + 3) / 4;
            if (std::any_of(first_slot, last_slot, [](bool used) { return used; }))
                return false;
            std::fill(first_slot, last_slot, true);

            const std::string_view name(reinterpret_cast<const char*>(record + DirectoryRecordHeaderSize), name_size);
            if (!valid_name(name))
                return false;
            const std::string folded_name = lowercase(name);
            if (!names.insert(folded_name).second)
                return false;
            std::string path = directory.prefix + folded_name;
            const Extent extent = {partition_offset + read_u32(record + 4) * SectorSize, read_u32(record + 8)};
            if (path.size() > MaxPathSize || !contains(extent.offset, extent.size))
                return false;
            if ((record[12] & DirectoryAttribute) != 0)
                pending_directories.push_back({path + '/', extent, directory.depth + 1});
            else
                m_files.emplace(std::move(path), extent);

            const std::uint16_t left = read_u16(record);
            const std::uint16_t right = read_u16(record + 2);
            if (left != 0)
                pending_nodes.push_back(std::size_t(left) * 4);
            if (right != 0)
                pending_nodes.push_back(std::size_t(right) * 4);
        }
    }
    return true;
}

std::optional<std::vector<std::uint8_t>> Xdvdfs::read(std::string_view relative_path, std::size_t max_size)
{
    if (!m_valid || !valid_path(relative_path))
        return std::nullopt;

    const auto file = m_files.find(lowercase(relative_path));
    if (file == m_files.end() || file->second.size > max_size)
        return std::nullopt;

    std::vector<std::uint8_t> data(file->second.size);
    if (!read_at(file->second.offset, data))
        return std::nullopt;
    return data;
}
}// namespace MikuPan::Xbox
