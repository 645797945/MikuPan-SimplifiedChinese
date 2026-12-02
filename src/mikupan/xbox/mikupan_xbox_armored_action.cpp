#include "mikupan_xbox_armored_action.h"

#include <array>
#include <utility>
#include <vector>

namespace MikuPan::Xbox
{
namespace
{
using Bytes = std::vector<std::uint8_t>;

constexpr std::size_t JapaneseXboxExecutableSize = 1851392;
constexpr std::string_view JapaneseXboxExecutableSha256 =
    "54cff7979d5b77a86c68ba09f9efd90335b465e38d39865a2a3a941b2c405def";

constexpr std::array<ComponentSourceFile, 1> Sources{{ArmoredActionSourceDetail}};

Bytes prepared;
} // namespace

ComponentImportResult PrepareArmoredActionSource(
    const std::filesystem::path& binary, std::string* error)
{
    prepared.clear();
    const auto cache = binary / std::filesystem::path(
        std::string(ArmoredActionSourceCacheRelativePath));
    const auto result = PrepareVerifiedComponentFiles(
        binary, cache, Sources, JapaneseXboxExecutableSize,
        JapaneseXboxExecutableSha256, error);
    if (result != ComponentImportResult::Cached && result != ComponentImportResult::Imported)
        return result;

    auto source = ReadVerifiedComponentSource(
        binary, cache, Sources, ArmoredActionSourceDetail.relative_path);
    if (!source)
    {
        if (error != nullptr)
            *error = "The imported Japanese Xbox armored action source failed size/SHA-256 revalidation.";
        return ComponentImportResult::InvalidSource;
    }
    prepared = std::move(*source);
    return result;
}

std::span<const std::uint8_t> ArmoredActionSourceBytes()
{
    return prepared;
}
} // namespace MikuPan::Xbox
