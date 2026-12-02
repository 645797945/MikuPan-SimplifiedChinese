#pragma once

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace MikuPan::Xbox
{
class Xdvdfs
{
public:
    explicit Xdvdfs(const std::filesystem::path& image);

    bool valid() const { return m_valid; }
    // Disc-relative paths use forward slashes and ASCII case-insensitive names.
    std::optional<std::vector<std::uint8_t>> read(std::string_view relative_path, std::size_t max_size);

private:
    struct Extent
    {
        std::uint64_t offset;
        std::uint32_t size;
    };

    bool index_partition(std::uint64_t partition_offset, Extent root);
    bool read_at(std::uint64_t offset, std::span<std::uint8_t> data);
    bool contains(std::uint64_t offset, std::uint64_t size) const;

    std::ifstream m_image;
    std::unordered_map<std::string, Extent> m_files;
    std::uint64_t m_image_size = 0;
    bool m_valid = false;
};
}// namespace MikuPan::Xbox
