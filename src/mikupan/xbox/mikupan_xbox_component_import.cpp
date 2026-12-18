#define WIN32_LEAN_AND_MEAN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include "mikupan_xbox_component_import.h"
#include "mikupan_xdvdfs.h"

extern "C"
{
#include <libavutil/mem.h>
#include <libavutil/sha.h>
}

#include <algorithm>
#include <array>
#include <atomic>
#include <cerrno>
#include <cstdint>
#include <cstring>
#include <fstream>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <system_error>
#include <vector>

namespace MikuPan::Xbox
{
namespace
{
namespace fs = std::filesystem;
using Bytes = std::vector<std::uint8_t>;

thread_local void (*cache_preparation_callback)() = nullptr;

constexpr std::string_view XboxExecutableHash =
    "54cff7979d5b77a86c68ba09f9efd90335b465e38d39865a2a3a941b2c405def";
constexpr std::size_t XboxExecutableSize = 1851392;
constexpr std::size_t MaximumComponentFileSize = 24 * 1024 * 1024;

constexpr std::array<ComponentSourceFile, 19> CharacterModelFiles{{
    {"Media/3ddata/man/anm/m000_miku.anm", 1133216,
     "acb551073818c6951c6bc367ee120a0053b8e69d308b64e60a9488240037c96e"},
    {"Media/3ddata/man/anm/m062_musya.anm", 269152,
     "61220ec4b01ca6737339218bc578a8af13f150730d14d47f173b14e9a1197625"},
    {"Media/3ddata/man/mdl/m000_miku.acs", 176944,
     "aaa1a323c46b7fb10d211a3cccd713d94d280c247113276d25a2a2f27eac4f09"},
    {"Media/3ddata/man/mdl/m000_miku.mpx", 380128,
     "a9b926432bf42c396b66162c71fd7da8dc2f85e678d25f2080e6d2c1d84d0814"},
    {"Media/3ddata/man/mdl/m000_miku.xpr", 376832,
     "2ed3d70e50e6b933e0ab13408df910d3c789b6cafd1b6b9d10af56fa18970eab"},
    {"Media/3ddata/man/mdl/m000_miku2.acs", 130032,
     "50fc0043e4739ca7e76e40a6fa117c37d47a47dc2a6a7edda837d9259c17dede"},
    {"Media/3ddata/man/mdl/m000_miku2.mpx", 393856,
     "6249093c00d35163c0efba119c8486e589d13e79d8025a7c05266f1f6a94dbb4"},
    {"Media/3ddata/man/mdl/m000_miku4.mpx", 387904,
     "8443b2188f901ec9baf5021fd6d15bfa9d4c39d4d29c305954eb103bd20600b2"},
    {"Media/3ddata/man/mdl/m000_miku4.xpr", 419840,
     "e7ace8a8d3e10decd42b1606f5a7ad9eee3ab0708bbc51b86252445a250c715b"},
    {"Media/3ddata/man/mdl/m000_miku5.mpx", 379200,
     "f807b4506dba61db115d9c27d6bcdd11db65248c5d3618a52195fc1bfd951e03"},
    {"Media/3ddata/man/mdl/m000_miku5.xpr", 382976,
     "e6dedf6aee225c5902112ee08a1b49fe8ecbf8bf06d779b37e7657237d75deaa"},
    {"Media/3ddata/man/mdl/m000_mikuj.mpx", 394832,
     "c50c009ab382fe1c40c36297e882fe74256b1f34915ef146ed38fda3fc0b212d"},
    {"Media/3ddata/man/mdl/m000_mikuj.xpr", 419840,
     "715c106b2109194f686cc19121e205a937f14d0419cd5e9f625ed0e3261d39ff"},
    {"Media/3ddata/man/mdl/m000_spe1.xpr", 419840,
     "ff4566b74a62e33bded730a4f741049fb7a3c4ed53f77a8b00e74088be7399bd"},
    {"Media/3ddata/man/mdl/m000_spe2.xpr", 419840,
     "2fb52ea751d3df41de1917067693588ab026e58715f585a20f060efe94ef5cbd"},
    {"Media/3ddata/man/mdl/m000_spe3.xpr", 419840,
     "3834e8a4e11aad0ac437dc9b66d07aef40a0c7168de8479a8cb79f745b425482"},
    {"Media/3ddata/man/mdl/m000_spe5.xpr", 419840,
     "692bf7088064df26020182195de7caa792f9fac4105ec6655042a38b0c803bcb"},
    {"Media/3ddata/man/mdl/m000_spe6.xpr", 419840,
     "d865a7ec6ca26ff940f4259db344a83c7d0d5fc0ad78e6cccbbc403bb59921e1"},
    {"Media/3ddata/man/mdl/m062_musya.mdl", 384912,
     "706d579cb34216e12b1899265b12dec33b9358bf33b90a5c8b581c05afc436da"},
}};

// Japanese Xbox finder label sheet. Its normal and highlighted Just Kill rows
// are decoded from textures 36 and 37.
constexpr std::array<ComponentSourceFile, 1> JustKillSpriteFiles{{
    {"Media/tim/xb_finder_j.xp2", 1060864,
     "bbc8c236922ef58b75d3050c690b747d5e9f2f578cb9aff58e10b0e31dbfe1e4"},
}};

std::atomic_uint32_t write_sequence{0};

std::optional<Bytes> ReadFile(const fs::path& path, std::size_t limit)
{
    std::ifstream file(path, std::ios::binary | std::ios::ate);
    const auto length = static_cast<std::streamoff>(file.tellg());
    if (length < 0 || static_cast<std::uintmax_t>(length) > limit)
        return std::nullopt;

    Bytes bytes(static_cast<std::size_t>(length));
    file.seekg(0);
    if (!file.read(reinterpret_cast<char*>(bytes.data()), length) ||
        file.peek() != std::char_traits<char>::eof())
        return std::nullopt;
    return bytes;
}

bool IsSafeRelativePath(std::string_view path)
{
    if (path.empty() || path.front() == '/' || path.back() == '/' ||
        path.find('\\') != std::string_view::npos || path.find(':') != std::string_view::npos)
        return false;
    if (!std::ranges::all_of(path, [](char value) {
            return (value >= 'a' && value <= 'z') || (value >= 'A' && value <= 'Z') ||
                   (value >= '0' && value <= '9') || value == '/' || value == '.' ||
                   value == '_' || value == '-';
        }))
        return false;

    std::size_t start = 0;
    while (start < path.size())
    {
        const std::size_t end = path.find('/', start);
        const std::string_view segment = path.substr(
            start, end == std::string_view::npos ? path.size() - start : end - start);
        if (segment.empty() || segment == "." || segment == "..")
            return false;
        start = end == std::string_view::npos ? path.size() : end + 1;
    }
    return true;
}

bool ValidFileList(std::span<const ComponentSourceFile> files)
{
    if (files.empty())
        return false;

    for (std::size_t i = 0; i < files.size(); ++i)
    {
        const auto& file = files[i];
        if (!IsSafeRelativePath(file.relative_path) || file.size == 0 ||
            file.size > MaximumComponentFileSize || file.sha256.size() != 64)
            return false;
        if (!std::ranges::all_of(file.sha256, [](char value) {
                return (value >= '0' && value <= '9') || (value >= 'a' && value <= 'f');
            }))
            return false;
        for (std::size_t j = 0; j < i; ++j)
        {
            if (files[j].relative_path == file.relative_path)
                return false;
        }
    }
    return true;
}

bool MatchesSource(const std::optional<Bytes>& bytes, const ComponentSourceFile& expected)
{
    if (!bytes || bytes->size() != expected.size)
        return false;

    const std::unique_ptr<AVSHA, decltype(&av_free)> hash(av_sha_alloc(), av_free);
    if (!hash || av_sha_init(hash.get(), 256) != 0)
        return false;

    std::array<std::uint8_t, 32> digest{};
    av_sha_update(hash.get(), bytes->data(), bytes->size());
    av_sha_final(hash.get(), digest.data());

    constexpr std::string_view Hex = "0123456789abcdef";
    std::array<char, 64> encoded{};
    for (std::size_t i = 0; i < digest.size(); ++i)
    {
        encoded[2 * i] = Hex[digest[i] >> 4];
        encoded[2 * i + 1] = Hex[digest[i] & 15];
    }
    return std::string_view(encoded.data(), encoded.size()) == expected.sha256;
}

bool CacheIsValid(const fs::path& cache_directory,
                  std::span<const ComponentSourceFile> files)
{
    for (const auto& expected : files)
    {
        if (!MatchesSource(ReadFile(cache_directory / fs::path(std::string(expected.relative_path)),
                                    expected.size), expected))
            return false;
    }
    return true;
}

bool IsMissingPathError(DWORD error)
{
    return error == ERROR_FILE_NOT_FOUND || error == ERROR_PATH_NOT_FOUND;
}

bool HasUnsafeCachePath(const fs::path& binary,
                        const fs::path& cache_directory,
                        std::span<const ComponentSourceFile> files)
{
    const fs::path relative_cache = cache_directory.lexically_relative(binary);
    if (relative_cache.empty() || relative_cache.is_absolute())
        return true;

    for (const auto& component : relative_cache)
    {
        if (component == "." || component == "..")
            return true;
    }

    const auto has_reparse_component = [&binary](const fs::path& relative_path) {
        fs::path current = binary;
        for (const auto& component : relative_path)
        {
            current /= component;
            const DWORD attributes = GetFileAttributesW(current.c_str());
            if (attributes == INVALID_FILE_ATTRIBUTES)
            {
                if (IsMissingPathError(GetLastError()))
                    break;
                return true;
            }
            if ((attributes & FILE_ATTRIBUTE_REPARSE_POINT) != 0)
                return true;
        }
        return false;
    };

    if (has_reparse_component(relative_cache))
        return true;
    for (const auto& file : files)
    {
        if (has_reparse_component(relative_cache /
                                  fs::path(std::string(file.relative_path))))
            return true;
    }
    return false;
}

bool WriteFileAtomically(const fs::path& destination,
                         std::span<const std::uint8_t> bytes,
                         std::string* error_message,
                         CacheFileValidator validate = nullptr)
{
    std::error_code error;
    fs::create_directories(destination.parent_path(), error);
    if (error)
    {
        if (error_message != nullptr)
            *error_message = "Could not create Xbox component cache directory " +
                             destination.parent_path().string() + ": " + error.message();
        return false;
    }

    auto temporary = destination;
    temporary += L"." + std::to_wstring(GetCurrentProcessId()) + L"." +
                 std::to_wstring(write_sequence.fetch_add(1)) + L".tmp";
    std::ofstream file(temporary, std::ios::binary | std::ios::trunc);
    file.write(reinterpret_cast<const char*>(bytes.data()),
               static_cast<std::streamsize>(bytes.size()));
    file.close();
    if (!file)
    {
        if (error_message != nullptr)
            *error_message = "Could not write Xbox component cache file " +
                             temporary.string() + ": " + std::strerror(errno);
        fs::remove(temporary, error);
        return false;
    }

    if (validate && !validate(temporary))
    {
        if (error_message != nullptr)
            *error_message = "Xbox component failed validation.";
        fs::remove(temporary, error);
        return false;
    }

    if (MoveFileExW(temporary.c_str(), destination.c_str(),
                    MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH))
        return true;

    if (error_message != nullptr)
    {
        const DWORD system_error = GetLastError();
        *error_message = "Could not atomically install Xbox component cache file " +
                         destination.string() + " (Windows error " +
                         std::to_string(system_error) + ").";
    }
    fs::remove(temporary, error);
    return false;
}

bool ImportFiles(const std::vector<Bytes>& source_files,
                 const fs::path& cache_directory,
                 std::span<const ComponentSourceFile> expected_files,
                 std::string* error_message)
{
    NotifyCachePreparationStarted();
    std::error_code error;
    fs::create_directories(cache_directory, error);
    if (error)
    {
        if (error_message != nullptr)
            *error_message = "Could not create Xbox component cache " +
                             cache_directory.string() + ": " + error.message();
        return false;
    }

    for (std::size_t i = 0; i < expected_files.size(); ++i)
    {
        const auto destination = cache_directory /
                                 fs::path(std::string(expected_files[i].relative_path));
        if (!WriteFileAtomically(destination, source_files[i], error_message))
            return false;
    }
    if (!CacheIsValid(cache_directory, expected_files))
    {
        if (error_message != nullptr)
            *error_message = "The installed Xbox component cache failed size/SHA-256 revalidation.";
        return false;
    }
    return true;
}

std::optional<std::vector<Bytes>> ReadComponentFiles(
    const std::function<std::optional<Bytes>(std::string_view, std::size_t)>& read,
    std::span<const ComponentSourceFile> files,
    std::string* error)
{
    std::vector<Bytes> contents;
    contents.reserve(files.size());
    for (const auto& file : files)
    {
        auto bytes = read(file.relative_path, file.size);
        if (!MatchesSource(bytes, file))
        {
            if (error != nullptr)
                *error = "Xbox component file is missing or failed size/SHA-256 validation: " +
                         std::string(file.relative_path);
            return std::nullopt;
        }
        contents.push_back(std::move(*bytes));
    }
    return contents;
}

bool IsIsoPath(const fs::path& path)
{
    const auto extension = path.extension().native();
    const auto is_letter = [](wchar_t actual, wchar_t lower) {
        return actual == lower || actual == static_cast<wchar_t>(lower - 'a' + 'A');
    };
    const bool iso = extension.size() == 4 && extension[0] == L'.' &&
                     is_letter(extension[1], L'i') && is_letter(extension[2], L's') &&
                     is_letter(extension[3], L'o');
    const bool xiso = extension.size() == 5 && extension[0] == L'.' &&
                      is_letter(extension[1], L'x') && is_letter(extension[2], L'i') &&
                      is_letter(extension[3], L's') && is_letter(extension[4], L'o');
    return iso || xiso;
}

bool HasAnyLooseFile(const fs::path& binary,
                     std::span<const ComponentSourceFile> files)
{
    for (const auto& file : files)
    {
        std::error_code error;
        if (fs::exists(binary / fs::path(std::string(file.relative_path)), error))
            return true;
    }
    return false;
}

} // namespace

void SetCachePreparationCallback(void (*callback)())
{
    cache_preparation_callback = callback;
}

void NotifyCachePreparationStarted()
{
    if (cache_preparation_callback != nullptr)
        cache_preparation_callback();
}

bool WritePreparedComponentCacheFile(const std::filesystem::path& binary,
                                     const std::filesystem::path& destination,
                                     std::span<const std::uint8_t> bytes,
                                     std::string* error,
                                     CacheFileValidator validate)
{
    if (error != nullptr)
        error->clear();
    if (HasUnsafeCachePath(binary, destination, {}))
    {
        if (error != nullptr)
            *error = "The Xbox component cache path escapes the game binary folder or traverses a reparse point.";
        return false;
    }
    return WriteFileAtomically(destination, bytes, error, validate);
}

std::optional<std::vector<std::uint8_t>> ReadVerifiedComponentSource(
    const fs::path& binary,
    const fs::path& cache_directory,
    std::span<const ComponentSourceFile> files,
    std::string_view relative_path)
{
    const auto source = std::ranges::find_if(files,
        [relative_path](const ComponentSourceFile& file) {
            return file.relative_path == relative_path;
        });
    if (source == files.end() || !ValidFileList(files)
        || HasUnsafeCachePath(binary, cache_directory, files))
        return std::nullopt;

    auto bytes = ReadFile(cache_directory / fs::path(std::string(source->relative_path)),
                          source->size);
    if (!MatchesSource(bytes, *source))
        return std::nullopt;
    return std::move(*bytes);
}
ComponentImportResult PrepareVerifiedComponentFiles(
    const fs::path& binary,
    const fs::path& cache_directory,
    std::span<const ComponentSourceFile> files,
    std::size_t executable_size,
    std::string_view executable_sha256,
    std::string* error,
    ComponentFileContents* verified_contents)
{
    if (error != nullptr)
        error->clear();
    if (verified_contents != nullptr)
        verified_contents->clear();
    if (!ValidFileList(files) || executable_size == 0 || executable_sha256.size() != 64)
    {
        if (error != nullptr)
            *error = "The Xbox source component manifest is invalid.";
        return ComponentImportResult::InvalidSource;
    }
    if (HasUnsafeCachePath(binary, cache_directory, files))
    {
        if (error != nullptr)
            *error = "The Xbox component cache path escapes the game binary folder or traverses a reparse point.";
        return ComponentImportResult::WriteFailed;
    }
    if (verified_contents != nullptr)
    {
        auto cached = ReadComponentFiles(
            [&cache_directory](std::string_view path, std::size_t size) {
                return ReadFile(cache_directory / fs::path(std::string(path)), size);
            }, files, nullptr);
        if (cached)
        {
            *verified_contents = std::move(*cached);
            return ComponentImportResult::Cached;
        }
    }
    else if (CacheIsValid(cache_directory, files))
        return ComponentImportResult::Cached;

    const auto import = [&](ComponentFileContents& contents) {
        const bool written = ImportFiles(contents, cache_directory, files, error);
        if (verified_contents != nullptr)
            *verified_contents = std::move(contents);
        return written ? ComponentImportResult::Imported : ComponentImportResult::WriteFailed;
    };

    bool found_source = HasAnyLooseFile(binary, files);
    if (found_source)
    {
        auto loose_files = ReadComponentFiles(
            [&binary](std::string_view path, std::size_t size) {
                return ReadFile(binary / fs::path(std::string(path)), size);
            }, files, error);
        if (loose_files)
            return import(*loose_files);
    }

    std::error_code directory_error;
    for (fs::directory_iterator it(binary, directory_error), end;
         !directory_error && it != end; it.increment(directory_error))
    {
        std::error_code file_error;
        if (!IsIsoPath(it->path()) || !it->is_regular_file(file_error))
            continue;

        found_source = true;
        Xdvdfs disc(it->path());
        if (!disc.valid())
            continue;

        const ComponentSourceFile executable{
            "default.xbe", executable_size, executable_sha256};
        if (!MatchesSource(disc.read(executable.relative_path, executable.size), executable))
        {
            if (error != nullptr)
                *error = "The supplied XISO does not match the Japanese Xbox executable identity.";
            continue;
        }

        auto disc_files = ReadComponentFiles(
            [&disc](std::string_view path, std::size_t size) {
                return disc.read(path, size);
            }, files, error);
        if (!disc_files)
            continue;
        return import(*disc_files);
    }

    if (error != nullptr && error->empty())
        *error = found_source ? "No valid Xbox component source set was found."
                              : "No Xbox component source was found.";
    return found_source ? ComponentImportResult::InvalidSource
                        : ComponentImportResult::NoSource;
}

ComponentImportResult PrepareCharacterModelSources(const fs::path& binary,
                                                     const fs::path& cache_directory,
                                                     std::string* error)
{
    return PrepareVerifiedComponentFiles(binary, cache_directory, CharacterModelFiles,
                                         XboxExecutableSize, XboxExecutableHash, error);
}

std::optional<std::vector<std::uint8_t>> ReadCharacterModelSource(
    const fs::path& binary,
    const fs::path& cache_directory,
    std::string_view relative_path)
{
    return ReadVerifiedComponentSource(binary, cache_directory, CharacterModelFiles,
                                       relative_path);
}

ComponentImportResult PrepareJustKillSpriteSource(const fs::path& binary,
                                                  const fs::path& cache_directory,
                                                  std::string* error)
{
    return PrepareVerifiedComponentFiles(binary, cache_directory, JustKillSpriteFiles,
                                         XboxExecutableSize, XboxExecutableHash, error);
}

std::optional<std::vector<std::uint8_t>> ReadJustKillSpriteSource(
    const fs::path& binary,
    const fs::path& cache_directory)
{
    return ReadVerifiedComponentSource(binary, cache_directory, JustKillSpriteFiles,
                                       "Media/tim/xb_finder_j.xp2");
}
} // namespace MikuPan::Xbox
