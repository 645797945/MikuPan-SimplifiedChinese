#include "mikupan_xbox_ending.h"

#include "mikupan_xbox_component_import.h"
#include "mikupan_xbox_gallery_assets.h"
#include "graphics/graph2d/message.h"
#include "mc/mc_exec.h"
#include "mc/mc_main.h"
#include "mikupan/mikupan_audio_bus.h"
#include "mikupan/rendering/mikupan_font_textures.h"
#include "mikupan/rendering/mikupan_gpu.h"
#include "mikupan/rendering/mikupan_renderer.h"
#include "mikupan/xbox/mikupan_xbox_save.h"
#include "mikupan/xbox/mikupan_xdvdfs.h"

#include <SDL3/SDL_audio.h>
#include <SDL3/SDL_log.h>
#include <SDL3/SDL_timer.h>

extern "C"
{
#include <libavcodec/avcodec.h>
#include <libavformat/avformat.h>
#include <libswresample/swresample.h>
#include <libavutil/mem.h>
#include <libavutil/sha.h>
}

#include <algorithm>
#include <array>
#include <cmath>
#include <fstream>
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

constexpr std::array<ComponentSourceFile, 5> kEndingSource{{
    {"Media/movie/scene5030.wmv", 22761275, "b3dc1695a018fa409923dae4eb518243b873a5eccd82f929bbbc21c7e3842558"},
    {"Media/tim/s_mode_3rdclearbg_1_j.xp2", 927744, "998b7d0f9fbf8b4a937b153b7846523663e3599a61a4cf965576029263b124af"},
    {"Media/tim/s_mode_3rdclearbg_2_j.xp2", 342016, "610417b7a44c8422c506739925a0d3af7bf299c42b629624ee9034d3d3b74f06"},
    {"Media/tim/s_mode_3rdclearbg_stf_j.xp2", 268288, "0ad552a52b9b9de8ccd530cb034098cb24ec25a21556b113b408cda4e39cf971"},
    {"Media/bgm/ao001_staff.wav", 5243016, "1e18ab45f30c3199d4578d472d1ded864a5ed3c0038b9dcb30f7bffef351e148"},
}};

// The movie is optional for Xbox feature availability. Some Japanese
// compatibility releases replace only this CG while retaining the original
// executable and all gameplay resources. Keep every non-movie ending asset
// behind the original exact size/SHA-256 checks.
constexpr std::array<ComponentSourceFile, 4> kEndingCoreSource{{
    kEndingSource[1],
    kEndingSource[2],
    kEndingSource[3],
    kEndingSource[4],
}};

constexpr std::array<ComponentSourceFile, 2> kFatalResultSource{{
    kEndingSource[2],
    {"Media/tim/m_slct_sty_dmy_j.xp2", 616448, "b657a51c460f14ae855e1cf47f020ed619a19362da44c6d3c9e02c7ca92b263e"},
}};
constexpr std::size_t kXboxExecutableSize = 1851392;
constexpr auto kXboxExecutableSha256 =
    "54cff7979d5b77a86c68ba09f9efd90335b465e38d39865a2a3a941b2c405def";

constexpr auto kEndingCache = ".mikupan-xbox/ending-source-v3";
constexpr std::size_t kThirdEndingMovieMaxSize = 64 * 1024 * 1024;
// FFmpeg reports 91.133 seconds for the Japanese Xbox scene5030.wmv stream
// (the ASF container duration also includes its preroll).
// A replacement CG may have a different encoding and file size, but its scene
// identity is retained by the fixed path and matching playback duration.
constexpr double kThirdEndingMovieDuration = 91.133;
constexpr double kThirdEndingMovieDurationTolerance = 0.75;
constexpr int kResultWidth = 640;
constexpr int kResultHeight = 480;
constexpr int kCreditsRate = 60;
constexpr int kFadeTicks = 20;
constexpr int kPhotoEnd = 5200;
constexpr int kStaffStart = 5400;
constexpr int kCreditsEnd = 5900;

fs::path ending_directory;
fs::path ending_binary;
std::string ending_movie;

struct CreditsState
{
    std::array<MikuPan_TextureInfo, 7> photos{};
    std::array<MikuPan_TextureInfo, 11> backgrounds{};
    std::array<MikuPan_TextureInfo, 11> text{};
    SDL_AudioStream* audio = nullptr;
    std::uint64_t start = 0;
    bool finishing = false;
};

CreditsState credits;
XboxP8Texture fatal_background{};
std::vector<XboxP8Texture> fatal_result_atlas;
MikuPan_TextureInfo fatal_background_texture{};
std::array<MikuPan_TextureInfo, 7> fatal_result_textures{};
MikuPan_TextureInfo fatal_save_texture{};

struct Sprite
{
    int texture;
    int u;
    int v;
    int w;
    int h;
};

using Bytes = std::vector<std::uint8_t>;

std::string Utf8Path(const fs::path& p);

void CloseFormat(AVFormatContext* value)
{
    if (value != nullptr)
        avformat_close_input(&value);
}

std::optional<Bytes> ReadMovieFile(const fs::path& path)
{
    std::ifstream file(path, std::ios::binary | std::ios::ate);
    const auto length = static_cast<std::streamoff>(file.tellg());
    if (length <= 0 || static_cast<std::uintmax_t>(length) > kThirdEndingMovieMaxSize)
        return std::nullopt;

    Bytes bytes(static_cast<std::size_t>(length));
    file.seekg(0);
    if (!file.read(reinterpret_cast<char*>(bytes.data()), length) ||
        file.peek() != std::char_traits<char>::eof())
        return std::nullopt;
    return bytes;
}

bool MatchesXboxExecutable(const std::optional<Bytes>& bytes)
{
    if (!bytes || bytes->size() != kXboxExecutableSize)
        return false;

    const std::unique_ptr<AVSHA, decltype(&av_free)> hash(av_sha_alloc(), av_free);
    if (!hash || av_sha_init(hash.get(), 256) != 0)
        return false;

    std::array<std::uint8_t, 32> digest{};
    av_sha_update(hash.get(), bytes->data(), bytes->size());
    av_sha_final(hash.get(), digest.data());

    constexpr std::string_view hex = "0123456789abcdef";
    std::array<char, 64> encoded{};
    for (std::size_t i = 0; i < digest.size(); ++i)
    {
        encoded[2 * i] = hex[digest[i] >> 4];
        encoded[2 * i + 1] = hex[digest[i] & 15];
    }
    return std::string_view(encoded.data(), encoded.size()) == kXboxExecutableSha256;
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

bool IsThirdEndingMoviePlayable(const fs::path& path)
{
    const std::string utf8_path = Utf8Path(path);
    AVFormatContext* opened = nullptr;
    if (avformat_open_input(&opened, utf8_path.c_str(), nullptr, nullptr) < 0)
        return false;
    const std::unique_ptr<AVFormatContext, decltype(&CloseFormat)>
        input(opened, CloseFormat);
    if (avformat_find_stream_info(input.get(), nullptr) < 0)
        return false;

    const int video_index = av_find_best_stream(input.get(), AVMEDIA_TYPE_VIDEO, -1, -1, nullptr, 0);
    if (video_index < 0)
        return false;

    double duration = input->duration > 0
        ? static_cast<double>(input->duration) / AV_TIME_BASE
        : -1.0;
    const AVStream* video = input->streams[video_index];
    if (duration <= 0.0 && video->duration != AV_NOPTS_VALUE)
        duration = video->duration * av_q2d(video->time_base);

    return duration > 0.0 &&
           std::abs(duration - kThirdEndingMovieDuration) <=
               kThirdEndingMovieDurationTolerance;
}

std::optional<Bytes> ReadFlexibleThirdEndingMovie(const fs::path& binary)
{
    const fs::path loose_path = binary / fs::path(std::string(kEndingSource[0].relative_path));
    std::error_code error;
    if (fs::is_regular_file(loose_path, error))
    {
        if (auto bytes = ReadMovieFile(loose_path))
            return bytes;
    }

    for (fs::directory_iterator it(binary, error), end; !error && it != end; it.increment(error))
    {
        std::error_code file_error;
        if (!IsIsoPath(it->path()) || !it->is_regular_file(file_error))
            continue;

        Xdvdfs disc(it->path());
        if (!disc.valid() ||
            !MatchesXboxExecutable(disc.read("default.xbe", kXboxExecutableSize)))
            continue;

        if (auto bytes = disc.read(kEndingSource[0].relative_path, kThirdEndingMovieMaxSize))
            return bytes;
    }
    return std::nullopt;
}

bool PrepareFlexibleThirdEndingMovie(const fs::path& binary, const fs::path& cache)
{
    const fs::path destination = cache / fs::path(std::string(kEndingSource[0].relative_path));
    std::error_code error;
    if (fs::is_regular_file(destination, error) && IsThirdEndingMoviePlayable(destination))
        return true;

    auto source = ReadFlexibleThirdEndingMovie(binary);
    if (!source)
        return false;
    if (!WritePreparedComponentCacheFile(binary, destination, *source, nullptr))
        return false;
    if (IsThirdEndingMoviePlayable(destination))
        return true;

    fs::remove(destination, error);
    return false;
}

constexpr std::array<Sprite, 11> kCreditSprites{{
    {7, 0, 0, 256, 32}, {9, 0, 3, 256, 45}, {2, 0, 3, 256, 45},
    {0, 0, 2, 256, 169}, {8, 0, 2, 256, 45}, {5, 0, 1, 256, 91},
    {1, 0, 2, 256, 45}, {4, 0, 2, 256, 45}, {3, 0, 2, 256, 45},
    {6, 0, 2, 256, 45}, {10, 1, 1, 254, 128},
}};

struct CreditEvent
{
    int label;
    int begin;
    int end;
    int x;
    int y;
};

// Japanese XBE crop table 0x18fcb8 and event table 0x18ffe8.
constexpr std::array<CreditEvent, 18> kCreditEvents{{
    {0, 500, 1100, 20, 32}, {1, 1200, 1700, 20, 32}, {2, 1800, 2400, 20, 32},
    {3, 2500, 3100, 20, 32}, {4, 3200, 3800, 20, 32}, {5, 3900, 4500, 20, 32},
    {6, 4600, 5200, 20, 32}, {18, 150, 400, 192, 224},
    {27, 520, 1080, 345, 330}, {26, 1220, 1680, 345, 330},
    {24, 1820, 2380, 345, 300}, {25, 1820, 2380, 345, 380},
    {23, 2520, 3080, 345, 320}, {21, 3220, 3780, 345, 290},
    {22, 3920, 4480, 345, 230}, {28, 3920, 4480, 345, 310},
    {19, 4620, 5180, 345, 300}, {20, 4620, 5180, 345, 380},
}};

constexpr std::array<std::array<int, 2>, 11> kBackgroundPositions{{
    {0, 0}, {512, 0}, {512, 128}, {0, 256}, {256, 256}, {512, 256},
    {0, 384}, {128, 384}, {256, 384}, {384, 384}, {512, 384},
}};

std::string Utf8Path(const fs::path& p)
{
    const auto bytes = p.u8string();
    return {bytes.begin(), bytes.end()};
}

MikuPan_TextureInfo UploadTexture(const XboxP8Texture& source)
{
    const int width = static_cast<int>(source.width);
    const int height = static_cast<int>(source.height);
    const unsigned id = MikuPan_GPUCreateTextureRGBA8(
        width, height, source.rgba.data(), width * 4, 0, 0);
    return {width, height, id, 0, 0};
}

template<std::size_t N>
bool LoadTextures(std::array<MikuPan_TextureInfo, N>& textures, std::size_t index)
{
    const auto& file = kEndingSource[index];
    const auto data = ReadVerifiedComponentSource(
        ending_binary, ending_directory, kEndingSource, file.relative_path);
    if (!data)
        return false;

    const auto decoded = DecodeXboxP8Textures(*data, N);
    if (!decoded)
        return false;
    for (std::size_t i = 0; i < N; ++i)
    {
        textures[i] = UploadTexture((*decoded)[i]);
        if (textures[i].id == 0)
            return false;
    }
    return true;
}

void PrepareFatalResult(const fs::path& binary, const fs::path& cache)
{
    fatal_background = {};
    fatal_result_atlas.clear();
    ComponentFileContents contents;
    PrepareVerifiedComponentFiles(
        binary, cache, kFatalResultSource, kXboxExecutableSize, kXboxExecutableSha256,
        nullptr, &contents);

    std::optional<std::vector<std::uint8_t>> cached_background;
    std::span<const std::uint8_t> background;
    if (!contents.empty())
    {
        background = contents.front();
    }
    else
    {
        // An existing credits cache may contain only the verified backdrop.
        cached_background = ReadVerifiedComponentSource(
            binary, cache, kFatalResultSource, kFatalResultSource.front().relative_path);
        if (!cached_background)
            return;
        background = *cached_background;
    }
    const auto tiles = DecodeXboxP8Textures(background, kBackgroundPositions.size());
    if (!tiles)
        return;

    fatal_background = {kResultWidth, kResultHeight,
                        std::vector<std::uint8_t>(kResultWidth * kResultHeight * 4)};
    for (std::size_t i = 0; i < tiles->size(); ++i)
    {
        const auto& tile = (*tiles)[i];
        const auto& [x, y] = kBackgroundPositions[i];
        const std::size_t width = std::min(tile.width, std::size_t(kResultWidth - x));
        const std::size_t height = std::min(tile.height, std::size_t(kResultHeight - y));
        for (std::size_t row = 0; row < height; ++row)
        {
            const auto* input = tile.rgba.data() + row * tile.width * 4;
            auto* output = fatal_background.rgba.data() + ((y + row) * kResultWidth + x) * 4;
            std::copy_n(input, width * 4, output);
            for (std::size_t col = 0; col < width; ++col)
                output[col * 4 + 3] = 255;
        }
    }

    if (contents.size() == kFatalResultSource.size())
    {
        if (auto decoded = DecodeXboxP8Textures(contents[1], fatal_result_textures.size()))
            fatal_result_atlas = std::move(*decoded);
    }
}

void ReleaseTextures(std::span<MikuPan_TextureInfo> textures)
{
    for (auto& texture : textures)
    {
        if (texture.id)
            MikuPan_GPUReleaseTexture(texture.id);
        texture = {};
    }
}

void ReleaseCredits()
{
    ReleaseTextures(credits.photos);
    ReleaseTextures(credits.backgrounds);
    ReleaseTextures(credits.text);
    if (credits.audio)
        SDL_DestroyAudioStream(credits.audio);
    credits = {};
}

void Draw(MikuPan_TextureInfo& texture, Sprite sprite, int x, int y, int alpha, int shade,
          int target_height = 0)
{
    constexpr float kPortHeightScale = 448.0f / 480.0f;
    MikuPan_RenderSprite(
        {static_cast<float>(sprite.u), static_cast<float>(sprite.v),
         static_cast<float>(sprite.w), static_cast<float>(sprite.h)},
        {static_cast<float>(x), y * kPortHeightScale,
         static_cast<float>(sprite.w), (target_height ? target_height : sprite.h) * kPortHeightScale},
        shade, shade, shade, alpha, &texture);
}

void DrawStaffBackground(int alpha, int shade)
{
    for (std::size_t i = 0; i < credits.backgrounds.size(); ++i)
    {
        auto& texture = credits.backgrounds[i];
        const auto& [x, y] = kBackgroundPositions[i];
        const int height = std::min(texture.height, 480 - y);
        Draw(texture, {static_cast<int>(i), 0, 0, texture.width, height}, x, y, alpha, shade);
    }
}

void DrawCredits(int tick)
{
    if (tick < kPhotoEnd)
    {
        for (const auto& event : kCreditEvents)
        {
            if (tick < event.begin || tick >= event.end)
                continue;
            const int fade = std::min({tick - event.begin, event.end - tick, kFadeTicks});
            const int alpha = fade * 255 / kFadeTicks;
            if (event.label < 7)
                Draw(credits.photos[event.label], {event.label, 0, 0, 320, 250},
                     event.x, event.y, alpha, 255);
            else
            {
                const auto& sprite = kCreditSprites[event.label - 18];
                Draw(credits.text[sprite.texture], sprite, event.x, event.y, alpha, 255);
            }
        }
    }
    else if (tick > kStaffStart)
    {
        const int alpha = std::min(tick - kStaffStart, kFadeTicks) * 255 / kFadeTicks;
        const int shade = (48 + 80 * std::min(kCreditsEnd - tick, kFadeTicks) / kFadeTicks) * 255 / 128;
        DrawStaffBackground(alpha, shade);
    }
    MikuPan_FlushTexturedSpriteBatch();
}

template<class T, void (*Free)(T**)>
void FreeAv(T* value)
{
    Free(&value);
}

std::vector<std::int16_t> DecodeEndingAudio(const char* path)
{
    AVFormatContext* opened = nullptr;
    if (avformat_open_input(&opened, path, nullptr, nullptr) < 0)
        return {};
    const std::unique_ptr<AVFormatContext, decltype(&FreeAv<AVFormatContext, avformat_close_input>)>
        input(opened, FreeAv<AVFormatContext, avformat_close_input>);
    if (avformat_find_stream_info(input.get(), nullptr) < 0)
        return {};

    const AVCodec* codec = nullptr;
    const int audio_index = av_find_best_stream(input.get(), AVMEDIA_TYPE_AUDIO, -1, -1, &codec, 0);
    if (audio_index < 0)
        return {};
    const std::unique_ptr<AVCodecContext, decltype(&FreeAv<AVCodecContext, avcodec_free_context>)>
        decoder(avcodec_alloc_context3(codec), FreeAv<AVCodecContext, avcodec_free_context>);
    if (!decoder || avcodec_parameters_to_context(decoder.get(), input->streams[audio_index]->codecpar) < 0 ||
        avcodec_open2(decoder.get(), codec, nullptr) < 0)
        return {};

    const AVChannelLayout stereo = AV_CHANNEL_LAYOUT_STEREO;
    SwrContext* resampler_ptr = nullptr;
    const int configured = swr_alloc_set_opts2(&resampler_ptr, &stereo, AV_SAMPLE_FMT_S16, EndingAudioRate,
                                               &decoder->ch_layout, decoder->sample_fmt,
                                               decoder->sample_rate, 0, nullptr);
    const std::unique_ptr<SwrContext, decltype(&FreeAv<SwrContext, swr_free>)>
        resampler(resampler_ptr, FreeAv<SwrContext, swr_free>);
    if (configured < 0 || swr_init(resampler.get()) < 0)
        return {};

    const std::unique_ptr<AVPacket, decltype(&FreeAv<AVPacket, av_packet_free>)>
        packet(av_packet_alloc(), FreeAv<AVPacket, av_packet_free>);
    const std::unique_ptr<AVFrame, decltype(&FreeAv<AVFrame, av_frame_free>)>
        frame(av_frame_alloc(), FreeAv<AVFrame, av_frame_free>);
    if (!packet || !frame)
        return {};

    constexpr std::size_t max_samples = 240 * EndingAudioRate * EndingAudioChannels;
    std::vector<std::int16_t> samples;
    const auto append = [&](const std::uint8_t** source, int frames) {
        const int capacity = swr_get_out_samples(resampler.get(), frames);
        if (capacity < 0 ||
            samples.size() + static_cast<std::size_t>(capacity) * EndingAudioChannels > max_samples)
            return false;
        const std::size_t offset = samples.size();
        samples.resize(offset + static_cast<std::size_t>(capacity) * EndingAudioChannels);
        auto* destination = reinterpret_cast<std::uint8_t*>(samples.data() + offset);
        const int produced = swr_convert(resampler.get(), &destination, capacity, source, frames);
        if (produced < 0)
            return false;
        samples.resize(offset + static_cast<std::size_t>(produced) * EndingAudioChannels);
        return true;
    };
    const auto decode = [&](const AVPacket* next_packet) {
        if (avcodec_send_packet(decoder.get(), next_packet) < 0)
            return false;
        int result;
        while ((result = avcodec_receive_frame(decoder.get(), frame.get())) >= 0)
        {
            if (!append(const_cast<const std::uint8_t**>(frame->extended_data), frame->nb_samples))
                return false;
            av_frame_unref(frame.get());
        }
        return result == AVERROR(EAGAIN) || result == AVERROR_EOF;
    };

    int result;
    while ((result = av_read_frame(input.get(), packet.get())) >= 0)
    {
        if (packet->stream_index == audio_index && !decode(packet.get()))
            return {};
        av_packet_unref(packet.get());
    }
    if (result != AVERROR_EOF || !decode(nullptr) || !append(nullptr, 0))
        return {};
    return samples;
}
} // namespace

void PrepareEndingAssets(const fs::path& binary)
{
    ending_directory.clear();
    ending_binary.clear();
    ending_movie.clear();
    const auto cache = binary / kEndingCache;
    // Prefer the complete Japanese Xbox set. This preserves the native
    // third-ending movie whenever its exact source is present.
    const auto imported = PrepareVerifiedComponentFiles(
        binary, cache, kEndingSource, kXboxExecutableSize, kXboxExecutableSha256);
    if (imported == ComponentImportResult::Cached || imported == ComponentImportResult::Imported)
    {
        ending_directory = cache;
        ending_binary = binary;
        ending_movie = Utf8Path(cache / fs::path(kEndingSource[0].relative_path));
    }
    else
    {
        // A CG-only replacement must not disable the rest of the Xbox
        // content. Import the four exact gameplay/credits assets separately.
        const auto core_imported = PrepareVerifiedComponentFiles(
            binary, cache, kEndingCoreSource, kXboxExecutableSize, kXboxExecutableSha256);
        if (core_imported == ComponentImportResult::Cached ||
            core_imported == ComponentImportResult::Imported)
        {
            ending_directory = cache;
            ending_binary = binary;
            if (PrepareFlexibleThirdEndingMovie(binary, cache))
            {
                ending_movie = Utf8Path(cache / fs::path(kEndingSource[0].relative_path));
                SDL_Log("Accepted Xbox third-ending movie by path and duration validation.");
            }
            else
            {
                SDL_Log("Xbox third-ending movie is unavailable or failed path/duration validation.");
            }
        }
    }
    // Earlier installations may only have the original verified cache left.
    if (ending_directory.empty())
    {
        const auto previous = binary / ".mikupan-xbox/ending-source-v1";
        const bool complete = std::ranges::all_of(kEndingSource, [&](const auto& file) {
            return ReadVerifiedComponentSource(binary, previous, kEndingSource,
                                               file.relative_path).has_value();
        });
        if (complete)
        {
            ending_directory = previous;
            ending_binary = binary;
            ending_movie = Utf8Path(previous / fs::path(kEndingSource[0].relative_path));
        }
    }
    PrepareFatalResult(binary, ending_directory.empty() ? cache : ending_directory);
}

const char* ThirdEndingMoviePath()
{
    return ending_movie.empty() ? nullptr : ending_movie.c_str();
}

void DrawThirdEndingCaption(unsigned int frame)
{
    // scene5030.srt (UTF-8). End timestamps are exclusive; punctuation is exact.
    struct CaptionCue
    {
        unsigned int begin_ms;
        unsigned int end_ms;
        const char* text;
    };
    static constexpr std::array<CaptionCue, 3> kCues{{
        {29166, 30500, "\xca\xca\x4d\xff"}, // 哥哥！
        {31000, 32383, "\xf2\x34\xaf\x55\xff"}, // 太好了
        {54766, 57050,
         "\xf1\x31\xf0\xb8\xb8\xf0\x11\xf0\x7e\x54\xb0\xf1\xf5\xff"}, // 请想起自己的使命
    }};

    if (!MikuPanFonts::UsesChineseGlyphGrid())
        return;

    // `frame` is g_vd.current_frame, the 1-based count of decoded video frames
    // (movie.cpp: increment at :912, first render at :1043). The stream is CFR
    // 30/1, and offline decode gives PTS_ms(frame) = floor((frame - 1) * 1000 / 30):
    // frame 1 = 0 ms, frame 876 = 29166 ms. Sampling the 30 fps frame clock with
    // a ceiling therefore gives exclusive-end windows [876,916), [931,973) and
    // [1644,1713), i.e. one frame later than treating frame 1 as 1/30 s.
    const unsigned int milliseconds = frame > 0 ? (frame - 1) * 1000 / 30 : 0;
    const char* caption = nullptr;
    for (const auto& cue : kCues)
    {
        if (milliseconds >= cue.begin_ms && milliseconds < cue.end_ms)
        {
            caption = cue.text;
            break;
        }
    }
    if (!caption)
        return;

    MikuPan_BeginLate2DOverlayQueue();
    DrawNativeVoiceCaptionLine(caption, 400.0f);
    MikuPan_EndLate2DOverlayQueue();
}

SDL_AudioStream* OpenEndingAudio(const char* path)
{
    const auto samples = DecodeEndingAudio(path);
    if (samples.empty())
        return nullptr;

    const SDL_AudioSpec format{SDL_AUDIO_S16, EndingAudioChannels, EndingAudioRate};
    SDL_AudioStream* stream = SDL_OpenAudioDeviceStream(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, &format, nullptr, nullptr);
    if (!stream)
        return nullptr;
    if (!SDL_PutAudioStreamData(stream, samples.data(), static_cast<int>(samples.size() * sizeof(samples[0]))) ||
        !SDL_FlushAudioStream(stream))
    {
        SDL_DestroyAudioStream(stream);
        return nullptr;
    }
    return stream;
}

bool BeginThirdEndingCredits()
{
    ReleaseCredits();
    if (ending_directory.empty() ||
        !LoadTextures(credits.photos, 1) || !LoadTextures(credits.backgrounds, 2) ||
        !LoadTextures(credits.text, 3))
    {
        ReleaseCredits();
        SDL_Log("Could not prepare Japanese Xbox ending textures.");
        return false;
    }
    const auto staff_path = Utf8Path(ending_directory / fs::path(kEndingSource[4].relative_path));
    credits.audio = OpenEndingAudio(staff_path.c_str());
    if (!credits.audio || !SDL_ResumeAudioStreamDevice(credits.audio))
    {
        ReleaseCredits();
        SDL_Log("Could not start Japanese Xbox ending soundtrack.");
        return false;
    }

    credits.start = SDL_GetTicksNS();
    SDL_SetAudioStreamGain(credits.audio, MikuPan_AudioGetMasterScale());
    return true;
}

bool StepThirdEndingCredits(bool skip_requested)
{
    if (!credits.audio)
        return false;
    if (credits.finishing)
    {
        return false;
    }

    const int tick = static_cast<int>(std::min<std::uint64_t>(
        (SDL_GetTicksNS() - credits.start) * kCreditsRate / SDL_NS_PER_SECOND, kCreditsEnd));
    if (skip_requested || tick >= kCreditsEnd)
    {
        SDL_ClearAudioStream(credits.audio);
        DrawStaffBackground(255, 48 * 255 / 128);
        MikuPan_FlushTexturedSpriteBatch();
        credits.finishing = true;
        return true;
    }

    SDL_SetAudioStreamGain(credits.audio, MikuPan_AudioGetMasterScale());
    DrawCredits(tick);
    return true;
}

void ReleaseThirdEndingCredits()
{
    ReleaseCredits();
}

bool DrawFatalResultBackground()
{
    if (fatal_background.rgba.empty())
        return false;
    if (!fatal_background_texture.id)
        fatal_background_texture = UploadTexture(fatal_background);
    if (!fatal_background_texture.id)
        return false;
    Draw(fatal_background_texture, {0, 0, 0, kResultWidth, kResultHeight}, 0, 0, 128, 128);
    MikuPan_FlushTexturedSpriteBatch();
    return true;
}

bool FatalResultOverlayReady()
{
    if (fatal_result_atlas.empty())
        return false;
    for (const std::size_t index : {1u, 2u, 4u, 5u, 6u})
    {
        auto& texture = fatal_result_textures[index];
        if (!texture.id)
            texture = UploadTexture(fatal_result_atlas[index]);
        if (!texture.id)
            return false;
    }
    return true;
}

void DrawFatalResultOverlay(int rank)
{
    const auto sprite = [](Sprite source, int x, int y, int height = 0) {
        Draw(fatal_result_textures[source.texture], source, x, y, 128, 128, height);
    };
    // The left and right halves include the four corners of the Xbox frame.
    sprite({5, 0, 0, 256, 27}, 106, 102);
    sprite({5, 0, 27, 172, 27}, 362, 102);
    sprite({5, 0, 54, 256, 27}, 106, 271);
    sprite({5, 0, 81, 172, 27}, 362, 271);
    sprite({6, 0, 0, 9, 64}, 106, 129, 142);
    sprite({6, 13, 0, 10, 64}, 524, 129, 142);
    sprite({1, 12, 90, 302, 53}, 169, 62);
    sprite({4, 0, 0, 176, 27}, 137, 123);
    sprite({4, 0, 30, 197, 27}, 137, 153);
    sprite({4, 0, 59, 170, 28}, 137, 183);
    sprite({2, 0, 0, 88, 28}, 403, 184);
    sprite({1, 277, 216, 151, 70}, 200, 215);
    sprite({1, 12 + std::clamp(rank, 0, 5) * 80, 0, 80, 89}, 390, 209);
    MikuPan_FlushTexturedSpriteBatch();
}

void ReleaseFatalResultTextures()
{
    ReleaseTextures(std::span(&fatal_background_texture, 1));
    ReleaseTextures(fatal_result_textures);
    ReleaseTextures(std::span(&fatal_save_texture, 1));
}

std::vector<std::uint8_t> BuildFatalResultPreview(int width, int height)
{
    if (fatal_background.rgba.empty() || width <= 0 || height <= 0)
        return {};
    const int image_width = std::min(width, height * kResultWidth / kResultHeight);
    const int image_height = std::min(height, width * kResultHeight / kResultWidth);
    const int left = (width - image_width) / 2;
    const int top = (height - image_height) / 2;
    std::vector<std::uint8_t> preview(std::size_t(width) * height * 4);
    for (std::size_t i = 3; i < preview.size(); i += 4)
        preview[i] = 255;
    for (int y = 0; y < image_height; ++y)
    {
        for (int x = 0; x < image_width; ++x)
        {
            const int source = (y * kResultHeight / image_height * kResultWidth +
                                x * kResultWidth / image_width) * 4;
            const auto destination = (std::size_t(y + top) * width + x + left) * 4;
            std::copy_n(fatal_background.rgba.data() + source, 4, preview.data() + destination);
        }
    }
    return preview;
}

const MikuPan_TextureInfo* FatalResultSaveTexture()
{
    if (!fatal_save_texture.id)
    {
        constexpr int preview_width = 88;
        constexpr int preview_height = 60;
        const auto preview = BuildFatalResultPreview(preview_width, preview_height);
        if (preview.empty())
            return nullptr;

        // The legacy save menu draws an 88x60 sprite using power-of-two GS UVs.
        XboxP8Texture padded{128, 64, std::vector<std::uint8_t>(128 * 64 * 4)};
        for (int row = 0; row < preview_height; ++row)
        {
            std::copy_n(preview.data() + row * preview_width * 4, preview_width * 4,
                        padded.rgba.data() + row * padded.width * 4);
        }
        fatal_save_texture = UploadTexture(padded);
    }
    return fatal_save_texture.id ? &fatal_save_texture : nullptr;
}

bool IsFatalClearSave(const fs::path& path)
{
    constexpr auto extension_size = MikuPanXbox::SaveExtensionSize;
    const auto file_size = mcGetFileSize(5);
    std::ifstream input(path, std::ios::binary | std::ios::ate);
    if (file_size < 16 + sizeof(MC_GAME_HEADER) + extension_size ||
        !input || input.tellg() != static_cast<std::streamoff>(mcGetFileSizeCeil(5, 4)))
        return false;

    MC_GAME_HEADER header{};
    input.seekg(16);
    if (!input.read(reinterpret_cast<char*>(&header), sizeof(header)) ||
        header.map_flg != 1 || header.msn_no != 5 || header.clear_flg != 1 ||
        header.difficult != 2)
        return false;

    MikuPanXbox::SaveExtension extension{};
    input.seekg(static_cast<std::streamoff>(file_size - extension.size()));
    std::string error;
    return input.read(reinterpret_cast<char*>(extension.data()), extension.size()) &&
        extension[MikuPanXbox::SaveFields::Profile] == 1 &&
        MikuPanXbox::ValidateSaveExtension(extension.data(), extension.size(), error);
}
} // namespace MikuPan::Xbox
