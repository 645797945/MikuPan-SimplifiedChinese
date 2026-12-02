#pragma once

#include "mikupan_xbox_component_import.h"

#include <cstdint>
#include <filesystem>
#include <span>
#include <string>
#include <string_view>

namespace MikuPan::Xbox
{
// Japanese Xbox chapter-four enemy action source. The XDVDFS entry spelling is
// exactly Media/enemy/ene_act4.obj; the complete 10057-byte file is retained.
inline constexpr ComponentSourceFile ArmoredActionSourceDetail{
    "Media/enemy/ene_act4.obj", 10057,
    "35409b09d91e665678bc93f9c00e846b41d1c249d9a4993338395e08579cb6e8"};

// Relative to the game binary folder. Kept separate from the character,
// finder, ghost, ending and Gallery caches.
inline constexpr std::string_view ArmoredActionSourceCacheRelativePath =
    ".mikupan-xbox/armored-action-source-v1";

// Imports the file from the loose source tree or a matching Japanese XISO and
// retains the entire verified source. On failure, previously prepared storage
// is cleared.
ComponentImportResult PrepareArmoredActionSource(
    const std::filesystem::path& binary, std::string* error = nullptr);

// Module-owned immutable view of the verified source. Empty until a successful
// prepare; the view remains valid until the next prepare.
std::span<const std::uint8_t> ArmoredActionSourceBytes();
} // namespace MikuPan::Xbox
