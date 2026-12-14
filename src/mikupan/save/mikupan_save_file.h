#pragma once

#include <filesystem>
#include <span>

namespace MikuPanSave
{
struct FileVersion
{
    std::filesystem::file_time_type modified;
    size_t size;
    size_t hash;
    bool operator==(const FileVersion&) const = default;
};

bool ReadVersion(const std::filesystem::path& path, std::span<char> buffer, FileVersion& version);
// A null version reserves a new filename. An existing save must match the list entry.
bool PublishSave(const std::filesystem::path& path, std::span<const char> bytes,
                 const FileVersion* selected);
}
