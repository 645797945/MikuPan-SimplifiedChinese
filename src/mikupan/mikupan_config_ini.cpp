#include "mikupan_config.h"

#include "debug/mikupan_logging.h"
#include "mikupan/io/mikupan_file.h"
#include "mikupan/save/mikupan_save_paths.h"

#include <SDL3/SDL_filesystem.h>
#include <SDL3/SDL_messagebox.h>
#include <SDL3/SDL_stdinc.h>
#ifdef __ANDROID__
#include <SDL3/SDL_system.h>
#endif

#include <cstring>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <mutex>
#include <sstream>
#include <string>
#include <system_error>
#include <exception>

#include "inipp.h"

namespace
{
using Ini = inipp::Ini<char>;
void MigrateLegacyProfile(const std::filesystem::path& new_profile);

bool PathExistsNoThrow(const std::filesystem::path& path, const char *context)
{
    std::error_code error;
    const bool exists = std::filesystem::exists(path, error);
    if (error)
    {
        info_log("Failed to check %s %s: %s",
                 context,
                 MikuPanSave::PathGenericUtf8(path).c_str(),
                 error.message().c_str());
        return false;
    }

    return exists;
}

bool CreateDirectoriesNoThrow(const std::filesystem::path& path,
                              const char *context)
{
    std::error_code error;
    std::filesystem::create_directories(path, error);
    if (error)
    {
        info_log("Failed to create %s %s: %s",
                 context,
                 MikuPanSave::PathGenericUtf8(path).c_str(),
                 error.message().c_str());
        return false;
    }

    return true;
}

std::filesystem::path GetDefaultConfigurationPath()
{
    const char *user_directory = SDL_getenv("MIKUPAN_USER_DIRECTORY");
    if (user_directory != nullptr && user_directory[0] != '\0')
    {
        const std::filesystem::path override_path =
            std::filesystem::u8path(user_directory);
        if (override_path.is_absolute())
        {
            return override_path / "mikupan.ini";
        }
    }

    char *base = SDL_GetPrefPath("Mikompilation", "MikuPan-CHS");
    if (base != nullptr && base[0] != '\0')
    {
        // SDL names the folder in UTF-8; a path made from a plain char string
        // would be read in the ANSI code page by MSVC.
        const std::filesystem::path path = std::filesystem::u8path(base);
        SDL_free(base);
        MigrateLegacyProfile(path);
        return path / "mikupan.ini";
    }

    if (base != nullptr)
    {
        SDL_free(base);
    }

    return std::filesystem::path("MikuPan-CHS") / "mikupan.ini";
}

bool HasRegularFile(const std::filesystem::path& directory, const char *name)
{
    std::error_code error;
    return std::filesystem::is_regular_file(directory / name, error) && !error;
}

bool HasDirectoryEntries(const std::filesystem::path& directory)
{
    std::error_code error;
    std::filesystem::directory_iterator iterator(directory, error);
    return error || iterator != std::filesystem::directory_iterator();
}

bool IsGeneratedProfileFile(const std::filesystem::path& profile,
                            const std::filesystem::path& file)
{
    std::error_code error;
    const auto relative = std::filesystem::relative(file, profile, error);
    if (error)
    {
        return false;
    }

    if (relative == ".mikupan-profile" || relative == "IMG_TEX_JP.BIN"
        || relative == "BASLUS-20388zero0"
        || relative == "memory-card-2")
    {
        return true;
    }

    for (const auto& component : relative)
    {
        if (component == "MikuPanPreviewCache")
        {
            return true;
        }
    }

    return false;
}

bool HasProfileData(const std::filesystem::path& directory)
{
    std::error_code error;
    const bool is_directory = std::filesystem::is_directory(directory, error);
    if (error)
    {
        return true;
    }
    if (!is_directory)
    {
        return false;
    }

    std::filesystem::recursive_directory_iterator iterator(directory, error);
    if (error)
    {
        return true;
    }

    const std::filesystem::recursive_directory_iterator end;
    while (iterator != end)
    {
        const auto current = iterator->path();
        if (iterator->is_symlink(error))
        {
            return true;
        }
        if (error)
        {
            return true;
        }
        if (iterator->is_directory(error))
        {
            if (error || !IsGeneratedProfileFile(directory, current))
            {
                return true;
            }
        }
        else if (iterator->is_regular_file(error))
        {
            if (error)
            {
                return true;
            }
            if (!IsGeneratedProfileFile(directory, current))
            {
                return true;
            }
        }
        else if (error)
        {
            return true;
        }

        iterator.increment(error);
        if (error)
        {
            return true;
        }
    }

    return false;
}

bool HasSimplifiedChineseConfiguration(const std::filesystem::path& directory)
{
    std::ifstream stream(directory / "mikupan.ini");
    if (!stream.is_open())
    {
        return false;
    }

    Ini ini;
    ini.parse(stream);
    const auto section = ini.sections.find("ui");
    if (section == ini.sections.end())
    {
        return false;
    }

    const auto language = section->second.find("language");
    return language != section->second.end()
           && language->second == "zh-Hans";
}

void ShowProfileNotice(const char *message)
{
    SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_INFORMATION, "MikuPan-SC",
                             message, nullptr);
}

void WriteProfileMarker(const std::filesystem::path& directory)
{
    std::ofstream marker(directory / ".mikupan-profile", std::ios::binary);
    if (marker.is_open())
    {
        marker << "MikuPan-SC\n";
    }
}

enum class LegacyProfileKind
{
    MikuPanSc,
    UpstreamMikuPan,
    Mixed,
    Unknown
};

LegacyProfileKind InspectLegacyProfile(
    const std::filesystem::path& directory)
{
    const bool has_chinese_ini =
        HasSimplifiedChineseConfiguration(directory);
    const bool has_japanese_cache =
        HasRegularFile(directory, "IMG_TEX_JP.BIN");
    const bool has_upstream_cache =
        HasRegularFile(directory, "IMG_TEX.BIN");

    if (has_upstream_cache && (has_chinese_ini || has_japanese_cache))
    {
        return LegacyProfileKind::Mixed;
    }
    if (has_chinese_ini || has_japanese_cache)
    {
        return LegacyProfileKind::MikuPanSc;
    }
    if (has_upstream_cache && !has_chinese_ini && !has_japanese_cache)
    {
        return LegacyProfileKind::UpstreamMikuPan;
    }
    return LegacyProfileKind::Unknown;
}

void MigrateLegacyProfile(const std::filesystem::path& new_profile)
{
    static std::once_flag checked;
    std::call_once(checked, [&]() {
        std::filesystem::path profile_directory = new_profile;
        while (!profile_directory.empty()
               && profile_directory.filename().empty())
        {
            const std::filesystem::path parent =
                profile_directory.parent_path();
            if (parent == profile_directory)
            {
                break;
            }
            profile_directory = parent;
        }

        const std::filesystem::path legacy_profile =
            profile_directory.parent_path() / "MikuPan";
        std::error_code error;
        const bool legacy_exists =
            std::filesystem::is_directory(legacy_profile, error) && !error
            && HasDirectoryEntries(legacy_profile);
        if (!legacy_exists)
        {
            if (!HasRegularFile(profile_directory, ".mikupan-profile"))
            {
                CreateDirectoriesNoThrow(profile_directory, "MikuPan-CHS profile");
                WriteProfileMarker(profile_directory);
            }
            return;
        }

        const LegacyProfileKind kind = InspectLegacyProfile(legacy_profile);
        const bool new_profile_has_data = HasProfileData(profile_directory);
        if (new_profile_has_data)
        {
            std::filesystem::create_directories(profile_directory, error);
            WriteProfileMarker(profile_directory);
            if (kind == LegacyProfileKind::MikuPanSc)
            {
                info_log("Preserved both profiles because MikuPan-CHS already contains user data: %s",
                         MikuPanSave::PathGenericUtf8(legacy_profile).c_str());
                ShowProfileNotice("检测到旧版简中目录和已有内容的 MikuPan-CHS。未合并、未删除旧目录，请先确认两个目录后再处理。");
            }
            else if (kind == LegacyProfileKind::Mixed)
            {
                ShowProfileNotice("旧目录同时包含简中版和原版内容，且 MikuPan-CHS 已有内容。未合并、未删除任何目录。");
            }
            else if (kind == LegacyProfileKind::UpstreamMikuPan)
            {
                ShowProfileNotice("检测到原版 MikuPan 用户目录和已有内容的 MikuPan-CHS。原版目录已保留。");
            }
            else
            {
                ShowProfileNotice("无法确认旧用户目录的版本归属，且 MikuPan-CHS 已有内容。未合并、未删除任何目录。");
            }
            return;
        }

        if (kind == LegacyProfileKind::MikuPanSc)
        {
            std::filesystem::remove_all(profile_directory, error);
            if (!error)
            {
                std::filesystem::rename(legacy_profile, profile_directory, error);
            }

            if (error)
            {
                error.clear();
                std::filesystem::create_directories(profile_directory, error);
                if (!error)
                {
                    for (const auto& entry :
                         std::filesystem::recursive_directory_iterator(legacy_profile, error))
                    {
                        if (error)
                        {
                            break;
                        }

                        const auto relative =
                            std::filesystem::relative(entry.path(), legacy_profile, error);
                        const auto destination = profile_directory / relative;
                        if (error)
                        {
                            break;
                        }

                        if (entry.is_directory(error))
                        {
                            std::filesystem::create_directories(destination, error);
                        }
                        else
                        {
                            std::filesystem::create_directories(destination.parent_path(), error);
                            std::filesystem::copy_file(entry.path(), destination,
                                                       std::filesystem::copy_options::overwrite_existing,
                                                       error);
                        }
                        if (error)
                        {
                            break;
                        }
                    }
                }
                if (!error)
                {
                    std::filesystem::remove_all(legacy_profile, error);
                }
            }

            if (!error)
            {
                info_log("Migrated the legacy MikuPan-SC profile to %s",
                         MikuPanSave::PathGenericUtf8(profile_directory).c_str());
                WriteProfileMarker(profile_directory);
                ShowProfileNotice("已将旧版 MikuPan-SC 的配置、存档和缓存迁移到 MikuPan-CHS。");
                return;
            }

            info_log("Could not migrate the legacy MikuPan-SC profile: %s",
                     error.message().c_str());
            std::error_code create_error;
            std::filesystem::create_directories(profile_directory, create_error);
            WriteProfileMarker(profile_directory);
            ShowProfileNotice("旧版存档迁移失败。原目录已保留，MikuPan-CHS 将作为新用户目录使用。");
            return;
        }

        std::filesystem::create_directories(profile_directory, error);
        WriteProfileMarker(profile_directory);
        if (kind == LegacyProfileKind::Mixed)
        {
            info_log("Legacy profile contains both MikuPan-SC and upstream cache evidence. It was preserved: %s",
                     MikuPanSave::PathGenericUtf8(legacy_profile).c_str());
            ShowProfileNotice("旧目录同时包含简中版和上游缓存，无法安全迁移。旧目录已保留，简中版将在 MikuPan-CHS 建立独立档案。");
        }
        else if (kind == LegacyProfileKind::UpstreamMikuPan)
        {
            info_log("Preserved the upstream MikuPan profile at %s",
                     MikuPanSave::PathGenericUtf8(legacy_profile).c_str());
            ShowProfileNotice("检测到原版 MikuPan 用户目录，已保留。简中版将在 MikuPan-CHS 使用独立档案。");
        }
        else
        {
            info_log("Legacy MikuPan profile ownership is ambiguous. It was preserved: %s",
                     MikuPanSave::PathGenericUtf8(legacy_profile).c_str());
            ShowProfileNotice("无法确认旧用户目录的版本归属。旧目录已保留，简中版将在 MikuPan-CHS 使用独立档案。");
        }
    });
}

std::filesystem::path GetDefaultConfigurationDirectory()
{
    return GetDefaultConfigurationPath().parent_path();
}

template <typename T>
std::string ConfigValueToString(T value)
{
    std::ostringstream stream;
    stream << value;
    return stream.str();
}

template <>
std::string ConfigValueToString(float value)
{
    std::ostringstream stream;
    stream << std::fixed << std::setprecision(3) << value;
    return stream.str();
}

template <typename T>
void SetValue(Ini& ini, const char *section, const char *key, T value)
{
    ini.sections[section][key] = ConfigValueToString(value);
}

template <typename T>
void ApplyValue(const Ini& ini, const char *section, const char *key, T& dst)
{
    const auto sec = ini.sections.find(section);
    if (sec == ini.sections.end())
    {
        return;
    }

    T value = dst;
    if (inipp::get_value(sec->second, key, value))
    {
        dst = value;
    }
    else if (sec->second.find(key) != sec->second.end())
    {
        info_log("Invalid config value ignored: [%s] %s", section, key);
    }
}

void ApplyString(const Ini& ini, const char *section, const char *key,
                 char *dst, size_t dst_size)
{
    const auto sec = ini.sections.find(section);
    if (sec == ini.sections.end())
    {
        return;
    }

    const auto entry = sec->second.find(key);
    if (entry == sec->second.end())
    {
        return;
    }

    std::strncpy(dst, entry->second.c_str(), dst_size - 1);
    dst[dst_size - 1] = '\0';
}

bool TryLoadConfigurationFile(const std::filesystem::path& path)
{
    if (!PathExistsNoThrow(path, "configuration file"))
    {
        return false;
    }

    std::ifstream stream(path);
    if (!stream.is_open())
    {
        info_log("Failed to open configuration file %s",
                 MikuPanSave::PathGenericUtf8(path).c_str());
        return false;
    }

    Ini ini;
    ini.parse(stream);
    ini.strip_trailing_comments();
    ini.default_section(ini.sections["DEFAULT"]);
    ini.interpolate();

    if (!ini.errors.empty())
    {
        for (const auto& line : ini.errors)
        {
            info_log("Configuration parse error in %s: %s",
                     MikuPanSave::PathGenericUtf8(path).c_str(), line.c_str());
        }
    }

    ApplyValue(ini, "renderer.window", "width", mikupan_configuration.renderer.window.width);
    ApplyValue(ini, "renderer.window", "height", mikupan_configuration.renderer.window.height);
    ApplyValue(ini, "renderer.render", "width", mikupan_configuration.renderer.render.width);
    ApplyValue(ini, "renderer.render", "height", mikupan_configuration.renderer.render.height);
    ApplyValue(ini, "renderer.render", "mode", mikupan_configuration.renderer.render_mode);
    ApplyValue(ini, "renderer.render", "scale_percent", mikupan_configuration.renderer.render_scale_percent);
    ApplyValue(ini, "renderer", "is_fullscreen", mikupan_configuration.renderer.is_fullscreen);
    ApplyValue(ini, "renderer", "window_mode", mikupan_configuration.renderer.window_mode);
    ApplyValue(ini, "renderer", "vsync", mikupan_configuration.renderer.vsync);
    ApplyValue(ini, "renderer", "lighting_mode", mikupan_configuration.renderer.lighting_mode);
    ApplyValue(ini, "renderer", "msaa_index", mikupan_configuration.renderer.msaa_index);
    ApplyValue(ini, "renderer", "shadow_resolution", mikupan_configuration.renderer.shadow_resolution);
    ApplyValue(ini, "renderer", "brightness", mikupan_configuration.renderer.brightness);
    ApplyValue(ini, "renderer", "gamma", mikupan_configuration.renderer.gamma);
    ApplyValue(ini, "renderer", "contrast", mikupan_configuration.renderer.contrast);
    ApplyValue(ini, "renderer", "shadow_depth", mikupan_configuration.renderer.shadow_depth);
    ApplyValue(ini, "renderer", "hdr_enabled", mikupan_configuration.renderer.hdr_enabled);
    ApplyValue(ini, "renderer", "hdr_paper_white", mikupan_configuration.renderer.hdr_paper_white);
    ApplyValue(ini, "renderer", "hdr_peak_luminance", mikupan_configuration.renderer.hdr_peak_luminance);
    ApplyValue(ini, "renderer", "dither_mode", mikupan_configuration.renderer.dither_mode);
    ApplyValue(ini, "renderer", "noise_mode", mikupan_configuration.renderer.noise_mode);
    ApplyValue(ini, "renderer", "smooth_2d", mikupan_configuration.renderer.smooth_2d);
    ApplyString(ini, "renderer", "gpu_driver",
                mikupan_configuration.renderer.gpu_driver,
                sizeof(mikupan_configuration.renderer.gpu_driver));
    ApplyValue(ini, "renderer", "gpu_debug", mikupan_configuration.renderer.gpu_debug);
    ApplyValue(ini, "renderer", "finder_viewport_mask_mode",
               mikupan_configuration.renderer.finder_viewport_mask_mode);
    ApplyValue(ini, "renderer", "hd_font_textures",
               mikupan_configuration.renderer.hd_font_textures);
    ApplyValue(ini, "renderer", "aspect_mode",
               mikupan_configuration.renderer.aspect_mode);
    ApplyValue(ini, "renderer", "aspect_custom",
               mikupan_configuration.renderer.aspect_custom);
    ApplyValue(ini, "crt", "enabled", mikupan_configuration.crt.enabled);
    ApplyValue(ini, "crt", "strength", mikupan_configuration.crt.strength);
    ApplyValue(ini, "crt", "curvature", mikupan_configuration.crt.curvature);
    ApplyValue(ini, "crt", "overscan", mikupan_configuration.crt.overscan);
    ApplyValue(ini, "crt", "scanline_strength", mikupan_configuration.crt.scanline_strength);
    ApplyValue(ini, "crt", "scanline_scale", mikupan_configuration.crt.scanline_scale);
    ApplyValue(ini, "crt", "scanline_thickness", mikupan_configuration.crt.scanline_thickness);
    ApplyValue(ini, "crt", "mask_strength", mikupan_configuration.crt.mask_strength);
    ApplyValue(ini, "crt", "mask_scale", mikupan_configuration.crt.mask_scale);
    ApplyValue(ini, "crt", "vignette_strength", mikupan_configuration.crt.vignette_strength);
    ApplyValue(ini, "crt", "vignette_size", mikupan_configuration.crt.vignette_size);
    ApplyValue(ini, "crt", "chroma_offset", mikupan_configuration.crt.chroma_offset);
    ApplyValue(ini, "crt", "blend_strength", mikupan_configuration.crt.blend_strength);
    ApplyValue(ini, "crt", "blend_radius", mikupan_configuration.crt.blend_radius);
    ApplyValue(ini, "crt", "noise_strength", mikupan_configuration.crt.noise_strength);
    ApplyValue(ini, "crt", "flicker_strength", mikupan_configuration.crt.flicker_strength);
    ApplyValue(ini, "crt", "glow_strength", mikupan_configuration.crt.glow_strength);
    ApplyValue(ini, "audio", "master", mikupan_configuration.audio.master);
    ApplyValue(ini, "flashlight_dust", "enabled",
               mikupan_configuration.flashlight_dust.enabled);
    ApplyValue(ini, "flashlight_dust", "ambient_enabled",
               mikupan_configuration.flashlight_dust.ambient_enabled);
    ApplyValue(ini, "flashlight_dust", "room_filter_enabled",
               mikupan_configuration.flashlight_dust.room_filter_enabled);
    ApplyValue(ini, "flashlight_dust", "level",
               mikupan_configuration.flashlight_dust.level);
    ApplyValue(ini, "flashlight_dust", "door_disturbance_enabled",
               mikupan_configuration.flashlight_dust.door_disturbance_enabled);
    ApplyValue(ini, "flashlight_dust", "door_disturbance_strength",
               mikupan_configuration.flashlight_dust.door_disturbance_strength);
    ApplyValue(ini, "flashlight_dust", "door_disturbance_duration",
               mikupan_configuration.flashlight_dust.door_disturbance_duration);
    ApplyValue(ini, "ui", "selected_theme", mikupan_configuration.selected_theme);
    ApplyValue(ini, "ui", "selected_font", mikupan_configuration.selected_font);
    ApplyValue(ini, "ui", "font_scale", mikupan_configuration.font_scale);
    ApplyString(ini, "ui", "language", mikupan_configuration.ui_language,
                sizeof(mikupan_configuration.ui_language));
    if (mikupan_configuration.ui_language[0] == '\0')
    {
        std::memcpy(mikupan_configuration.ui_language,
                    mikupan_default_configuration.ui_language,
                    sizeof(mikupan_configuration.ui_language));
    }
    ApplyValue(ini, "ui", "show_fps", mikupan_configuration.show_fps);
    ApplyValue(ini, "ui", "minimap_enabled",
               mikupan_configuration.minimap_enabled);
    ApplyValue(ini, "ui", "cursor_auto_hide_enabled",
               mikupan_configuration.cursor_auto_hide_enabled);
    ApplyValue(ini, "gameplay", "flashlight_style",
               mikupan_configuration.flashlight_style);
    ApplyValue(ini, "gameplay", "number_door_fix_localization",
               mikupan_configuration.number_door_fix_localization);
    ApplyValue(ini, "gameplay", "keep_finder_raised_for_apparitions",
               mikupan_configuration.keep_finder_raised_for_apparitions);
    ApplyValue(ini, "ui", "title_room_background",
               mikupan_configuration.title_room_background);
    ApplyValue(ini, "ui", "title_dither",
               mikupan_configuration.title_dither);
    ApplyValue(ini, "gameplay", "text_mods_enabled",
               mikupan_configuration.text_mods_enabled);
    ApplyValue(ini, "gameplay", "album_photo_png_export_enabled",
               mikupan_configuration.album_photo_png_export_enabled);
    ApplyValue(ini, "third_person_camera", "enabled",
               mikupan_configuration.third_person_camera.enabled);
    ApplyValue(ini, "third_person_camera", "distance",
               mikupan_configuration.third_person_camera.distance);
    float legacy_shoulder_height = 520.0f;
    ApplyValue(ini, "third_person_camera", "height", legacy_shoulder_height);
    if (legacy_shoulder_height != 520.0f)
        mikupan_configuration.third_person_camera.height = legacy_shoulder_height;
    ApplyValue(ini, "third_person_camera", "eye_height",
               mikupan_configuration.third_person_camera.height);
    ApplyValue(ini, "third_person_camera", "side",
               mikupan_configuration.third_person_camera.side);
    ApplyValue(ini, "third_person_camera", "look_ahead",
               mikupan_configuration.third_person_camera.look_ahead);
    ApplyValue(ini, "third_person_camera", "interest_height",
               mikupan_configuration.third_person_camera.interest_height);
    ApplyValue(ini, "third_person_camera", "fov_deg",
               mikupan_configuration.third_person_camera.fov_deg);
    ApplyValue(ini, "third_person_camera", "left_shoulder",
               mikupan_configuration.third_person_camera.left_shoulder);
    ApplyValue(ini, "third_person_camera", "collision",
               mikupan_configuration.third_person_camera.collision);
    ApplyValue(ini, "third_person_camera", "auto_follow",
               mikupan_configuration.third_person_camera.auto_follow);
    ApplyValue(ini, "third_person_camera", "invert_y",
               mikupan_configuration.third_person_camera.invert_y);
    ApplyValue(ini, "third_person_camera", "event_camera",
               mikupan_configuration.third_person_camera.event_camera);
    ApplyValue(ini, "third_person_camera", "look_speed",
               mikupan_configuration.third_person_camera.look_speed);
    ApplyValue(ini, "third_person_camera", "smoothing",
               mikupan_configuration.third_person_camera.smoothing);
    auto& shoulder = mikupan_configuration.third_person_camera;
    const auto& section = ini.sections["third_person_camera"];
    if (!section.count("rest_pitch_deg") && section.count("distance"))
    {
        // Upgrade only the complete 0.1.2 framing preset. Custom framing already
        // gets its downward angle from the difference between the two heights.
        if (shoulder.distance == 900 && shoulder.height == 650 && shoulder.side == 120
            && shoulder.look_ahead == 1100 && shoulder.interest_height == 360
            && shoulder.fov_deg == 51 && shoulder.smoothing == 0.25f)
        {
            const auto& defaults = mikupan_default_configuration.third_person_camera;
            shoulder.distance = defaults.distance;
            shoulder.height = defaults.height;
            shoulder.side = defaults.side;
            shoulder.look_ahead = defaults.look_ahead;
            shoulder.interest_height = defaults.interest_height;
            shoulder.fov_deg = defaults.fov_deg;
            shoulder.smoothing = defaults.smoothing;
        }
        else
        {
            shoulder.rest_pitch_deg = 0.0f;
        }
    }
    ApplyValue(ini, "third_person_camera", "yaw_speed_deg", shoulder.yaw_speed_deg);
    ApplyValue(ini, "third_person_camera", "pitch_speed_deg", shoulder.pitch_speed_deg);
    ApplyValue(ini, "third_person_camera", "rest_pitch_deg", shoulder.rest_pitch_deg);
    ApplyValue(ini, "third_person_camera", "turn_speed_deg", shoulder.turn_speed_deg);
    ApplyValue(ini, "third_person_camera", "quick_turn", shoulder.quick_turn);
    ApplyValue(ini, "third_person_camera", "l3_run", shoulder.l3_run);
    ApplyValue(ini, "input", "move_deadzone_percent", mikupan_configuration.input.move_deadzone_percent);
    ApplyValue(ini, "input", "aim_deadzone_percent", mikupan_configuration.input.aim_deadzone_percent);
    ApplyValue(ini, "first_person_camera", "enabled",
               mikupan_configuration.first_person_camera.enabled);
    ApplyValue(ini, "first_person_camera", "r3_toggle_enabled",
               mikupan_configuration.first_person_camera.r3_toggle_enabled);
    ApplyValue(ini, "first_person_camera", "auto_run_enabled",
               mikupan_configuration.first_person_camera.auto_run_enabled);
    ApplyValue(ini, "first_person_camera", "eye_height",
               mikupan_configuration.first_person_camera.eye_height);
    ApplyValue(ini, "first_person_camera", "eye_forward",
               mikupan_configuration.first_person_camera.eye_forward);
    ApplyValue(ini, "first_person_camera", "look_distance",
               mikupan_configuration.first_person_camera.look_distance);
    ApplyValue(ini, "first_person_camera", "fov_deg",
               mikupan_configuration.first_person_camera.fov_deg);
    ApplyValue(ini, "first_person_camera", "stick_yaw_speed_deg",
               mikupan_configuration.first_person_camera.stick_yaw_speed_deg);
    ApplyValue(ini, "first_person_camera", "stick_pitch_speed_deg",
               mikupan_configuration.first_person_camera.stick_pitch_speed_deg);
    ApplyValue(ini, "input", "selected_gamepad_index",
               mikupan_configuration.input.selected_gamepad_index);
    ApplyValue(ini, "input", "rumble_enabled",
               mikupan_configuration.input.rumble_enabled);
    ApplyValue(ini, "input", "left_trigger_percent", mikupan_configuration.input.left_trigger_percent);
    ApplyValue(ini, "input", "right_trigger_percent", mikupan_configuration.input.right_trigger_percent);
    ApplyValue(ini, "input", "finder_gyro_enabled",
               mikupan_configuration.input.finder_gyro.enabled);
    ApplyValue(ini, "input", "finder_gyro_sensitivity",
               mikupan_configuration.input.finder_gyro.sensitivity);
    ApplyValue(ini, "input", "finder_gyro_invert_x",
               mikupan_configuration.input.finder_gyro.invert_x);
    ApplyValue(ini, "input", "finder_gyro_invert_y",
               mikupan_configuration.input.finder_gyro.invert_y);
    ApplyValue(ini, "input", "finder_gyro_turn_axis",
               mikupan_configuration.input.finder_gyro.turn_axis);
    ApplyValue(ini, "input", "bindings_saved",
               mikupan_configuration.input.bindings_saved);
    for (int i = 0; i < 16; i++)
    {
        const std::string base = "btn" + std::to_string(i) + "_";
        ApplyValue(ini, "input", (base + "kind").c_str(),
                   mikupan_configuration.input.controller_kind[i]);
        ApplyValue(ini, "input", (base + "code").c_str(),
                   mikupan_configuration.input.controller_code[i]);
        ApplyValue(ini, "input", (base + "kb").c_str(),
                   mikupan_configuration.input.keyboard_scancode[i]);
    }
    for (int i = 0; i < 4; i++)
    {
        const std::string base = "stick" + std::to_string(i) + "_";
        ApplyValue(ini, "input", (base + "axis").c_str(),
                   mikupan_configuration.input.stick_axis[i]);
        ApplyValue(ini, "input", (base + "invert").c_str(),
                   mikupan_configuration.input.stick_invert[i]);
        ApplyValue(ini, "input", (base + "kbneg").c_str(),
                   mikupan_configuration.input.stick_kb_neg[i]);
        ApplyValue(ini, "input", (base + "kbpos").c_str(),
                   mikupan_configuration.input.stick_kb_pos[i]);
    }
    ApplyValue(ini, "input.action_profile", "saved",
               mikupan_configuration.input.action_profile_saved);
    ApplyValue(ini, "input.action_profile", "layout",
               mikupan_configuration.input.action_profile_layout);
    ApplyValue(ini, "input.action_profile", "enabled",
               mikupan_configuration.input.action_profile_enabled);
    ApplyValue(ini, "input.action_profile", "subjective_move",
               mikupan_configuration.input.action_profile_subjective_move);
    ApplyValue(ini, "input.action_profile", "dpad_subjective_move",
               mikupan_configuration.input.action_profile_dpad_subjective_move);
    ApplyValue(ini, "input.action_profile", "stick_subjective_move",
               mikupan_configuration.input.action_profile_stick_subjective_move);
    ApplyValue(ini, "input", "movement_style_override_enabled",
               mikupan_configuration.input.movement_style_override_enabled);
    ApplyValue(ini, "input.action_profile", "finder_reverse_y",
               mikupan_configuration.input.action_profile_finder_reverse_y);
    ApplyValue(ini, "input.action_profile", "finder_swap_sticks",
               mikupan_configuration.input.action_profile_finder_swap_sticks);
    ApplyValue(ini, "input", "finder_dpad_film_swap_enabled",
               mikupan_configuration.input.finder_dpad_film_swap_enabled);
    ApplyValue(ini, "input", "mirror_stone_hud_enabled",
               mikupan_configuration.input.mirror_stone_hud_enabled);
    ApplyValue(ini, "input", "improved_movement_collisions_enabled",
               mikupan_configuration.input.improved_movement_collisions_enabled);
    ApplyValue(ini, "input", "finder_mouse_enabled",
               mikupan_configuration.input.finder_mouse_enabled);
    ApplyValue(ini, "input", "finder_mouse_sensitivity",
               mikupan_configuration.input.finder_mouse_sensitivity);
    ApplyValue(ini, "input", "special_bindings_saved",
               mikupan_configuration.input.special_bindings_saved);
    ApplyValue(ini, "input", "special_bindings_count",
               mikupan_configuration.input.special_bindings_count);
    ApplyValue(ini, "input", "camera_activation_mode",
               mikupan_configuration.input.camera_activation_mode);
    for (int i = 0; i < 6; i++)
    {
        const std::string base = "special" + std::to_string(i) + "_";
        ApplyValue(ini, "input", (base + "kind").c_str(),
                   mikupan_configuration.input.special_bind_kind[i]);
        ApplyValue(ini, "input", (base + "code").c_str(),
                   mikupan_configuration.input.special_bind_code[i]);
    }
    for (int i = 0; i < 16; i++)
    {
        ApplyValue(ini, "input.action_profile",
                   ("normal_action" + std::to_string(i)).c_str(),
                   mikupan_configuration.input.action_profile_normal[i]);
        ApplyValue(ini, "input.action_profile",
                   ("finder_action" + std::to_string(i)).c_str(),
                   mikupan_configuration.input.action_profile_finder[i]);
    }

    ApplyString(ini, "paths", "data_folder", mikupan_configuration.data_folder,
                sizeof(mikupan_configuration.data_folder));

    info_log("Loaded configuration from %s", MikuPanSave::PathGenericUtf8(path).c_str());
    return true;
}

bool TrySaveConfigurationFile(const std::filesystem::path& path)
{
    const auto parent = path.parent_path();
    if (!parent.empty() && !PathExistsNoThrow(parent, "configuration directory"))
    {
        if (!CreateDirectoriesNoThrow(parent, "configuration directory"))
        {
            return false;
        }
    }

    try
    {
    std::ofstream stream(path, std::ios::trunc);
    if (!stream.is_open())
    {
        info_log("Failed to open configuration file for writing %s",
                 MikuPanSave::PathGenericUtf8(path).c_str());
        return false;
    }

    Ini ini;
    SetValue(ini, "renderer.window", "width", mikupan_configuration.renderer.window.width);
    SetValue(ini, "renderer.window", "height", mikupan_configuration.renderer.window.height);
    SetValue(ini, "renderer.render", "width", mikupan_configuration.renderer.render.width);
    SetValue(ini, "renderer.render", "height", mikupan_configuration.renderer.render.height);
    SetValue(ini, "renderer.render", "mode", mikupan_configuration.renderer.render_mode);
    SetValue(ini, "renderer.render", "scale_percent", mikupan_configuration.renderer.render_scale_percent);
    SetValue(ini, "renderer", "is_fullscreen", mikupan_configuration.renderer.is_fullscreen);
    SetValue(ini, "renderer", "window_mode", mikupan_configuration.renderer.window_mode);
    SetValue(ini, "renderer", "vsync", mikupan_configuration.renderer.vsync);
    SetValue(ini, "renderer", "lighting_mode", mikupan_configuration.renderer.lighting_mode);
    SetValue(ini, "renderer", "msaa_index", mikupan_configuration.renderer.msaa_index);
    SetValue(ini, "renderer", "shadow_resolution", mikupan_configuration.renderer.shadow_resolution);
    SetValue(ini, "renderer", "brightness", mikupan_configuration.renderer.brightness);
    SetValue(ini, "renderer", "gamma", mikupan_configuration.renderer.gamma);
    SetValue(ini, "renderer", "contrast", mikupan_configuration.renderer.contrast);
    SetValue(ini, "renderer", "shadow_depth", mikupan_configuration.renderer.shadow_depth);
    SetValue(ini, "renderer", "hdr_enabled", mikupan_configuration.renderer.hdr_enabled);
    SetValue(ini, "renderer", "hdr_paper_white", mikupan_configuration.renderer.hdr_paper_white);
    SetValue(ini, "renderer", "hdr_peak_luminance", mikupan_configuration.renderer.hdr_peak_luminance);
    SetValue(ini, "renderer", "dither_mode", mikupan_configuration.renderer.dither_mode);
    SetValue(ini, "renderer", "noise_mode", mikupan_configuration.renderer.noise_mode);
    SetValue(ini, "renderer", "smooth_2d", mikupan_configuration.renderer.smooth_2d);
    ini.sections["renderer"]["gpu_driver"] =
        mikupan_configuration.renderer.gpu_driver;
    SetValue(ini, "renderer", "gpu_debug", mikupan_configuration.renderer.gpu_debug);
    SetValue(ini, "renderer", "finder_viewport_mask_mode",
             mikupan_configuration.renderer.finder_viewport_mask_mode);
    SetValue(ini, "renderer", "hd_font_textures",
             mikupan_configuration.renderer.hd_font_textures);
    SetValue(ini, "renderer", "aspect_mode",
             mikupan_configuration.renderer.aspect_mode);
    SetValue(ini, "renderer", "aspect_custom",
             mikupan_configuration.renderer.aspect_custom);
    SetValue(ini, "crt", "enabled", mikupan_configuration.crt.enabled);
    SetValue(ini, "crt", "strength", mikupan_configuration.crt.strength);
    SetValue(ini, "crt", "curvature", mikupan_configuration.crt.curvature);
    SetValue(ini, "crt", "overscan", mikupan_configuration.crt.overscan);
    SetValue(ini, "crt", "scanline_strength", mikupan_configuration.crt.scanline_strength);
    SetValue(ini, "crt", "scanline_scale", mikupan_configuration.crt.scanline_scale);
    SetValue(ini, "crt", "scanline_thickness", mikupan_configuration.crt.scanline_thickness);
    SetValue(ini, "crt", "mask_strength", mikupan_configuration.crt.mask_strength);
    SetValue(ini, "crt", "mask_scale", mikupan_configuration.crt.mask_scale);
    SetValue(ini, "crt", "vignette_strength", mikupan_configuration.crt.vignette_strength);
    SetValue(ini, "crt", "vignette_size", mikupan_configuration.crt.vignette_size);
    SetValue(ini, "crt", "chroma_offset", mikupan_configuration.crt.chroma_offset);
    SetValue(ini, "crt", "blend_strength", mikupan_configuration.crt.blend_strength);
    SetValue(ini, "crt", "blend_radius", mikupan_configuration.crt.blend_radius);
    SetValue(ini, "crt", "noise_strength", mikupan_configuration.crt.noise_strength);
    SetValue(ini, "crt", "flicker_strength", mikupan_configuration.crt.flicker_strength);
    SetValue(ini, "crt", "glow_strength", mikupan_configuration.crt.glow_strength);
    SetValue(ini, "audio", "master", mikupan_configuration.audio.master);
    SetValue(ini, "flashlight_dust", "enabled",
             mikupan_configuration.flashlight_dust.enabled);
    SetValue(ini, "flashlight_dust", "ambient_enabled",
             mikupan_configuration.flashlight_dust.ambient_enabled);
    SetValue(ini, "flashlight_dust", "room_filter_enabled",
             mikupan_configuration.flashlight_dust.room_filter_enabled);
    SetValue(ini, "flashlight_dust", "level",
             mikupan_configuration.flashlight_dust.level);
    SetValue(ini, "flashlight_dust", "door_disturbance_enabled",
             mikupan_configuration.flashlight_dust.door_disturbance_enabled);
    SetValue(ini, "flashlight_dust", "door_disturbance_strength",
             mikupan_configuration.flashlight_dust.door_disturbance_strength);
    SetValue(ini, "flashlight_dust", "door_disturbance_duration",
             mikupan_configuration.flashlight_dust.door_disturbance_duration);
    SetValue(ini, "ui", "selected_theme", mikupan_configuration.selected_theme);
    SetValue(ini, "ui", "selected_font", mikupan_configuration.selected_font);
    SetValue(ini, "ui", "font_scale", mikupan_configuration.font_scale);
    ini.sections["ui"]["language"] = mikupan_configuration.ui_language;
    SetValue(ini, "ui", "show_fps", mikupan_configuration.show_fps);
    SetValue(ini, "ui", "minimap_enabled",
             mikupan_configuration.minimap_enabled);
    SetValue(ini, "ui", "cursor_auto_hide_enabled",
             mikupan_configuration.cursor_auto_hide_enabled);
    SetValue(ini, "gameplay", "flashlight_style",
             mikupan_configuration.flashlight_style);
    SetValue(ini, "gameplay", "number_door_fix_localization",
             mikupan_configuration.number_door_fix_localization);
    SetValue(ini, "gameplay", "keep_finder_raised_for_apparitions",
             mikupan_configuration.keep_finder_raised_for_apparitions);
    SetValue(ini, "ui", "title_room_background",
             mikupan_configuration.title_room_background);
    SetValue(ini, "ui", "title_dither",
             mikupan_configuration.title_dither);
    SetValue(ini, "gameplay", "text_mods_enabled",
             mikupan_configuration.text_mods_enabled);
    SetValue(ini, "gameplay", "album_photo_png_export_enabled",
             mikupan_configuration.album_photo_png_export_enabled);
    SetValue(ini, "third_person_camera", "enabled",
             mikupan_configuration.third_person_camera.enabled);
    SetValue(ini, "third_person_camera", "distance",
             mikupan_configuration.third_person_camera.distance);
    SetValue(ini, "third_person_camera", "eye_height",
             mikupan_configuration.third_person_camera.height);
    SetValue(ini, "third_person_camera", "side",
             mikupan_configuration.third_person_camera.side);
    SetValue(ini, "third_person_camera", "look_ahead",
             mikupan_configuration.third_person_camera.look_ahead);
    SetValue(ini, "third_person_camera", "interest_height",
             mikupan_configuration.third_person_camera.interest_height);
    SetValue(ini, "third_person_camera", "fov_deg",
             mikupan_configuration.third_person_camera.fov_deg);
    SetValue(ini, "third_person_camera", "left_shoulder",
             mikupan_configuration.third_person_camera.left_shoulder);
    SetValue(ini, "third_person_camera", "collision",
             mikupan_configuration.third_person_camera.collision);
    SetValue(ini, "third_person_camera", "auto_follow",
             mikupan_configuration.third_person_camera.auto_follow);
    SetValue(ini, "third_person_camera", "invert_y",
             mikupan_configuration.third_person_camera.invert_y);
    SetValue(ini, "third_person_camera", "event_camera",
             mikupan_configuration.third_person_camera.event_camera);
    SetValue(ini, "third_person_camera", "look_speed",
             mikupan_configuration.third_person_camera.look_speed);
    SetValue(ini, "third_person_camera", "smoothing",
             mikupan_configuration.third_person_camera.smoothing);
    const auto& shoulder = mikupan_configuration.third_person_camera;
    SetValue(ini, "third_person_camera", "yaw_speed_deg", shoulder.yaw_speed_deg);
    SetValue(ini, "third_person_camera", "pitch_speed_deg", shoulder.pitch_speed_deg);
    SetValue(ini, "third_person_camera", "rest_pitch_deg", shoulder.rest_pitch_deg);
    SetValue(ini, "third_person_camera", "turn_speed_deg", shoulder.turn_speed_deg);
    SetValue(ini, "third_person_camera", "quick_turn", shoulder.quick_turn);
    SetValue(ini, "third_person_camera", "l3_run", shoulder.l3_run);
    SetValue(ini, "input", "move_deadzone_percent", mikupan_configuration.input.move_deadzone_percent);
    SetValue(ini, "input", "aim_deadzone_percent", mikupan_configuration.input.aim_deadzone_percent);
    SetValue(ini, "first_person_camera", "enabled",
             mikupan_configuration.first_person_camera.enabled);
    SetValue(ini, "first_person_camera", "r3_toggle_enabled",
             mikupan_configuration.first_person_camera.r3_toggle_enabled);
    SetValue(ini, "first_person_camera", "auto_run_enabled",
             mikupan_configuration.first_person_camera.auto_run_enabled);
    SetValue(ini, "first_person_camera", "eye_height",
             mikupan_configuration.first_person_camera.eye_height);
    SetValue(ini, "first_person_camera", "eye_forward",
             mikupan_configuration.first_person_camera.eye_forward);
    SetValue(ini, "first_person_camera", "look_distance",
             mikupan_configuration.first_person_camera.look_distance);
    SetValue(ini, "first_person_camera", "fov_deg",
             mikupan_configuration.first_person_camera.fov_deg);
    SetValue(ini, "first_person_camera", "stick_yaw_speed_deg",
             mikupan_configuration.first_person_camera.stick_yaw_speed_deg);
    SetValue(ini, "first_person_camera", "stick_pitch_speed_deg",
             mikupan_configuration.first_person_camera.stick_pitch_speed_deg);
    SetValue(ini, "input", "selected_gamepad_index",
             mikupan_configuration.input.selected_gamepad_index);
    SetValue(ini, "input", "rumble_enabled",
             mikupan_configuration.input.rumble_enabled);
    SetValue(ini, "input", "left_trigger_percent", mikupan_configuration.input.left_trigger_percent);
    SetValue(ini, "input", "right_trigger_percent", mikupan_configuration.input.right_trigger_percent);
    SetValue(ini, "input", "finder_gyro_enabled",
             mikupan_configuration.input.finder_gyro.enabled);
    SetValue(ini, "input", "finder_gyro_sensitivity",
             mikupan_configuration.input.finder_gyro.sensitivity);
    SetValue(ini, "input", "finder_gyro_invert_x",
             mikupan_configuration.input.finder_gyro.invert_x);
    SetValue(ini, "input", "finder_gyro_invert_y",
             mikupan_configuration.input.finder_gyro.invert_y);
    SetValue(ini, "input", "finder_gyro_turn_axis",
             mikupan_configuration.input.finder_gyro.turn_axis);
    SetValue(ini, "input", "bindings_saved",
             mikupan_configuration.input.bindings_saved);
    if (mikupan_configuration.input.bindings_saved)
    {
        for (int i = 0; i < 16; i++)
        {
            const std::string base = "btn" + std::to_string(i) + "_";
            SetValue(ini, "input", (base + "kind").c_str(),
                     mikupan_configuration.input.controller_kind[i]);
            SetValue(ini, "input", (base + "code").c_str(),
                     mikupan_configuration.input.controller_code[i]);
            SetValue(ini, "input", (base + "kb").c_str(),
                     mikupan_configuration.input.keyboard_scancode[i]);
        }
        for (int i = 0; i < 4; i++)
        {
            const std::string base = "stick" + std::to_string(i) + "_";
            SetValue(ini, "input", (base + "axis").c_str(),
                     mikupan_configuration.input.stick_axis[i]);
            SetValue(ini, "input", (base + "invert").c_str(),
                     mikupan_configuration.input.stick_invert[i]);
            SetValue(ini, "input", (base + "kbneg").c_str(),
                     mikupan_configuration.input.stick_kb_neg[i]);
            SetValue(ini, "input", (base + "kbpos").c_str(),
                     mikupan_configuration.input.stick_kb_pos[i]);
        }
        SetValue(ini, "input.action_profile", "saved",
                 mikupan_configuration.input.action_profile_saved);
        SetValue(ini, "input.action_profile", "layout",
                 mikupan_configuration.input.action_profile_layout);
        SetValue(ini, "input.action_profile", "enabled",
                 mikupan_configuration.input.action_profile_enabled);
        SetValue(ini, "input.action_profile", "subjective_move",
                 mikupan_configuration.input.action_profile_subjective_move);
        SetValue(ini, "input.action_profile", "dpad_subjective_move",
                 mikupan_configuration.input.action_profile_dpad_subjective_move);
        SetValue(ini, "input.action_profile", "stick_subjective_move",
                 mikupan_configuration.input.action_profile_stick_subjective_move);
        SetValue(ini, "input", "movement_style_override_enabled",
                 mikupan_configuration.input.movement_style_override_enabled);
        SetValue(ini, "input.action_profile", "finder_reverse_y",
                 mikupan_configuration.input.action_profile_finder_reverse_y);
        SetValue(ini, "input.action_profile", "finder_swap_sticks",
                 mikupan_configuration.input.action_profile_finder_swap_sticks);
        SetValue(ini, "input", "finder_dpad_film_swap_enabled",
                 mikupan_configuration.input.finder_dpad_film_swap_enabled);
        SetValue(ini, "input", "mirror_stone_hud_enabled",
                 mikupan_configuration.input.mirror_stone_hud_enabled);
        SetValue(ini, "input", "improved_movement_collisions_enabled",
                 mikupan_configuration.input.improved_movement_collisions_enabled);
        SetValue(ini, "input", "finder_mouse_enabled",
                 mikupan_configuration.input.finder_mouse_enabled);
        SetValue(ini, "input", "finder_mouse_sensitivity",
                 mikupan_configuration.input.finder_mouse_sensitivity);
        SetValue(ini, "input", "special_bindings_saved",
                 mikupan_configuration.input.special_bindings_saved);
        SetValue(ini, "input", "special_bindings_count",
                 mikupan_configuration.input.special_bindings_count);
        SetValue(ini, "input", "camera_activation_mode",
                 mikupan_configuration.input.camera_activation_mode);
        for (int i = 0; i < 6; i++)
        {
            const std::string base = "special" + std::to_string(i) + "_";
            SetValue(ini, "input", (base + "kind").c_str(),
                     mikupan_configuration.input.special_bind_kind[i]);
            SetValue(ini, "input", (base + "code").c_str(),
                     mikupan_configuration.input.special_bind_code[i]);
        }
        for (int i = 0; i < 16; i++)
        {
            SetValue(ini, "input.action_profile",
                     ("normal_action" + std::to_string(i)).c_str(),
                     mikupan_configuration.input.action_profile_normal[i]);
            SetValue(ini, "input.action_profile",
                     ("finder_action" + std::to_string(i)).c_str(),
                     mikupan_configuration.input.action_profile_finder[i]);
        }
    }

    ini.sections["paths"]["data_folder"] = mikupan_configuration.data_folder;

    ini.generate(stream);
    if (!stream.good())
    {
        info_log("Failed to write configuration file %s", MikuPanSave::PathGenericUtf8(path).c_str());
        return false;
    }

    stream.close();

    if (!stream.good())
    {
        info_log("Failed to write configuration file %s", MikuPanSave::PathGenericUtf8(path).c_str());
        return false;
    }

    info_log("Saved configuration to %s", MikuPanSave::PathGenericUtf8(path).c_str());
    return true;
    }
    catch (const std::exception& error)
    {
        info_log("Failed to save configuration file %s: %s",
                 MikuPanSave::PathGenericUtf8(path).c_str(), error.what());
        return false;
    }
    catch (...)
    {
        info_log("Failed to save configuration file %s",
                 MikuPanSave::PathGenericUtf8(path).c_str());
        return false;
    }
}
}

extern "C" void MikuPan_LoadConfiguration(const char *filename)
{
    if (filename != nullptr && filename[0] != '\0')
    {
        TryLoadConfigurationFile(std::filesystem::u8path(filename));
    }
    else
    {
        const std::filesystem::path default_path = GetDefaultConfigurationPath();
        info_log("Default configuration path: %s",
                 MikuPanSave::PathGenericUtf8(default_path).c_str());
        if (!TryLoadConfigurationFile(default_path))
        {
            TryLoadConfigurationFile("mikupan.ini");
        }
    }

#ifndef _WIN32
    if (mikupan_configuration.data_folder[0] == '\0')
    {
#ifdef __ANDROID__
        const char *base = SDL_GetAndroidExternalStoragePath();
        if (base == nullptr || base[0] == '\0')
        {
            base = SDL_GetAndroidInternalStoragePath();
        }
#else
        const char *base = MikuPan_GetBaseDirectory();
#endif
        if (base != nullptr)
        {
            std::strncpy(mikupan_configuration.data_folder, base,
                         sizeof(mikupan_configuration.data_folder) - 1);
            mikupan_configuration.data_folder
                [sizeof(mikupan_configuration.data_folder) - 1] = '\0';
        }
    }
#endif

    MikuPan_ConfigurationValidate();
}

extern "C" int MikuPan_SaveConfiguration(const char *filename)
{
    MikuPan_ConfigurationValidate();

    if (filename != nullptr && filename[0] != '\0')
    {
        return TrySaveConfigurationFile(std::filesystem::u8path(filename)) ? 1 : 0;
    }

    const std::filesystem::path default_path = GetDefaultConfigurationPath();
    info_log("Default configuration path: %s",
             MikuPanSave::PathGenericUtf8(default_path).c_str());
    return TrySaveConfigurationFile(default_path) ? 1 : 0;
}

extern "C" int MikuPan_ResolveUserPath(const char *path, char *buffer,
                                        size_t buffer_size)
{
    if (path == nullptr || buffer == nullptr || buffer_size == 0)
    {
        return 0;
    }

    std::filesystem::path relative_path;
    for (const auto& part : std::filesystem::u8path(path).relative_path())
    {
        if (part.empty() || part == "." || part == "..")
        {
            continue;
        }

        relative_path /= part;
    }

    const std::filesystem::path resolved_path =
        (GetDefaultConfigurationDirectory() / relative_path).lexically_normal();
    const std::filesystem::path parent = resolved_path.parent_path();
    if (!parent.empty() && !PathExistsNoThrow(parent, "user data directory"))
    {
        if (!CreateDirectoriesNoThrow(parent, "user data directory"))
        {
            return 0;
        }
    }

    const std::string resolved = MikuPanSave::PathGenericUtf8(resolved_path);

    if (resolved.size() + 1 > buffer_size)
    {
        info_log("User path too long: %s", resolved.c_str());
        return 0;
    }

    std::strcpy(buffer, resolved.c_str());
    return 1;
}
