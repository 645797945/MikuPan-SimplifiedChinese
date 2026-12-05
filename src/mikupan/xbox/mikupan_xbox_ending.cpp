#include "mikupan_xbox_ending.h"

#include "mikupan_xbox_component_import.h"
#include "mikupan_xbox_gallery_assets.h"
#include "graphics/graph2d/message.h"
#include "mikupan/mikupan_audio_bus.h"
#include "mikupan/rendering/mikupan_font_textures.h"
#include "mikupan/rendering/mikupan_gpu.h"
#include "mikupan/rendering/mikupan_renderer.h"

#include <SDL3/SDL_audio.h>
#include <SDL3/SDL_log.h>
#include <SDL3/SDL_timer.h>

extern "C"
{
#include <libavcodec/avcodec.h>
#include <libavformat/avformat.h>
#include <libswresample/swresample.h>
}

#include <algorithm>
#include <array>
#include <memory>
#include <string>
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

constexpr auto kEndingCache = ".mikupan-xbox/ending-source-v1";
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

struct Sprite
{
    int texture;
    int u;
    int v;
    int w;
    int h;
};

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
        const auto& source = (*decoded)[i];
        auto& texture = textures[i];
        texture.width = static_cast<int>(source.width);
        texture.height = static_cast<int>(source.height);
        texture.id = MikuPan_GPUCreateTextureRGBA8(texture.width, texture.height,
                                                    source.rgba.data(), texture.width * 4, 0, 0);
        if (texture.id == 0)
            return false;
    }
    return true;
}

void ReleaseCredits()
{
    using Textures = std::span<MikuPan_TextureInfo>;
    for (auto textures : {Textures(credits.photos), Textures(credits.backgrounds),
                          Textures(credits.text)})
    {
        for (const auto& texture : textures)
        {
            if (texture.id)
                MikuPan_GPUReleaseTexture(texture.id);
        }
    }
    if (credits.audio)
        SDL_DestroyAudioStream(credits.audio);
    credits = {};
}

void Draw(MikuPan_TextureInfo& texture, Sprite sprite, int x, int y, int alpha, int shade)
{
    constexpr float kPortHeightScale = 448.0f / 480.0f;
    MikuPan_RenderSprite(
        {static_cast<float>(sprite.u), static_cast<float>(sprite.v),
         static_cast<float>(sprite.w), static_cast<float>(sprite.h)},
        {static_cast<float>(x), y * kPortHeightScale,
         static_cast<float>(sprite.w), sprite.h * kPortHeightScale},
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
    const auto imported = PrepareVerifiedComponentFiles(
        binary, cache, kEndingSource, 1851392,
        "54cff7979d5b77a86c68ba09f9efd90335b465e38d39865a2a3a941b2c405def");
    if (imported == ComponentImportResult::Cached || imported == ComponentImportResult::Imported)
    {
        ending_directory = cache;
        ending_binary = binary;
        ending_movie = Utf8Path(cache / fs::path(kEndingSource[0].relative_path));
    }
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
        DrawThirdEndingBackground();
        credits.finishing = true;
        return true;
    }

    SDL_SetAudioStreamGain(credits.audio, MikuPan_AudioGetMasterScale());
    DrawCredits(tick);
    return true;
}

void DrawThirdEndingBackground()
{
    if (credits.backgrounds[0].id == 0)
        return;

    DrawStaffBackground(255, 48 * 255 / 128);
    MikuPan_FlushTexturedSpriteBatch();
}

void ReleaseThirdEndingCredits()
{
    ReleaseCredits();
}
} // namespace MikuPan::Xbox
