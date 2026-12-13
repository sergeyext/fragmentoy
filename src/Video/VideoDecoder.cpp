#include <algorithm>
#include <cmath>
#include <limits>
#include <stdexcept>
#include <string>

extern "C" {
#include <libavcodec/avcodec.h>
#include <libavformat/avformat.h>
#include <libavutil/error.h>
#include <libavutil/pixdesc.h>
#include <libswscale/swscale.h>
}

#include "Video/VideoTiming.hpp"

#include "VideoDecoder.hpp"


namespace Ftoy::Video
{

static std::runtime_error failure(const char* operation, const int code)
{
    char buffer[AV_ERROR_MAX_STRING_SIZE] {};
    av_strerror(code, buffer, sizeof(buffer));
    return std::runtime_error(std::string(operation) + ": " + buffer);
}

struct VideoDecoder::State
{
    std::stop_token stop;
    AVFormatContext* format = nullptr;
    AVCodecContext* codec = nullptr;
    AVFrame* frame = nullptr;
    AVPacket* packet = nullptr;
    SwsContext* scaler = nullptr;
    int stream = -1;
    int width = 0;
    int height = 0;
    AVPixelFormat pixelFormat = AV_PIX_FMT_NONE;
    std::size_t bytes = 0;
    bool inputEnded = false;
    bool draining = false;
    bool packetPending = false;
    VideoTimestampState timing;

    ~State()
    {
        sws_freeContext(scaler);
        av_packet_free(&packet);
        av_frame_free(&frame);
        avcodec_free_context(&codec);
        avformat_close_input(&format);
    }
};

VideoDecoder::VideoDecoder(const std::filesystem::path& path, const std::stop_token stop) : state(std::make_unique<State>())
{
    state->stop = stop;
    state->format = avformat_alloc_context();
    if (state->format == nullptr) throw std::runtime_error("Allocating video format failed");
    state->format->interrupt_callback = {[](void* opaque) -> int {
        return static_cast<State*>(opaque)->stop.stop_requested() ? 1 : 0;
    }, state.get()};
    const auto encodedPath = path.u8string();
    const auto filename = std::string(encodedPath.begin(), encodedPath.end());
    auto result = avformat_open_input(&state->format, filename.c_str(), nullptr, nullptr);
    if (result < 0) throw failure("Opening video", result);
    result = avformat_find_stream_info(state->format, nullptr);
    if (result < 0) throw failure("Reading video streams", result);
    const AVCodec* decoder = nullptr;
    result = av_find_best_stream(state->format, AVMEDIA_TYPE_VIDEO, -1, -1, &decoder, 0);
    if (result < 0) throw failure("Finding video stream", result);
    state->stream = result;
    state->codec = avcodec_alloc_context3(decoder);
    if (state->codec == nullptr) throw std::runtime_error("Allocating video codec failed");
    result = avcodec_parameters_to_context(state->codec, state->format->streams[state->stream]->codecpar);
    if (result < 0) throw failure("Reading codec parameters", result);
    result = avcodec_open2(state->codec, decoder, nullptr);
    if (result < 0) throw failure("Opening video codec", result);
    state->width = state->codec->width;
    state->height = state->codec->height;
    if (state->width <= 0 || state->height <= 0 || state->width > std::numeric_limits<int>::max() / 4 ||
        static_cast<std::size_t>(state->width) > std::numeric_limits<std::size_t>::max() / 4 /
            static_cast<std::size_t>(state->height))
        throw std::runtime_error("Invalid video dimensions");
    state->bytes = static_cast<std::size_t>(state->width) * static_cast<std::size_t>(state->height) * 4;
    state->frame = av_frame_alloc();
    state->packet = av_packet_alloc();
    if (state->frame == nullptr || state->packet == nullptr) throw std::runtime_error("Allocating video frame failed");
}

VideoDecoder::~VideoDecoder() = default;

int VideoDecoder::width() const
{
    return state->width;
}

int VideoDecoder::height() const
{
    return state->height;
}

std::size_t VideoDecoder::frameBytes() const
{
    return state->bytes;
}

double VideoDecoder::durationHint() const
{
    const auto* stream = state->format->streams[state->stream];
    auto duration = stream->duration > 0 ? stream->duration * av_q2d(stream->time_base) : 0.0;
    if ((!std::isfinite(duration) || duration <= 0) && state->format->duration > 0)
        duration = static_cast<double>(state->format->duration) / AV_TIME_BASE;
    return std::isfinite(duration) && duration > 0 ? duration : 0;
}

bool VideoDecoder::next(const std::span<std::uint8_t> pixels, VideoFrameInfo& info)
{
    if (pixels.size() != state->bytes) throw std::runtime_error("Invalid video frame buffer size");
    for (;;)
    {
        auto result = avcodec_receive_frame(state->codec, state->frame);
        if (result == 0)
        {
            auto* frame = state->frame;
            if (frame->width != state->width || frame->height != state->height)
                throw std::runtime_error("Video resolution changed during playback");
            const auto format = static_cast<AVPixelFormat>(frame->format);
            if (state->pixelFormat != AV_PIX_FMT_NONE && state->pixelFormat != format)
                throw std::runtime_error("Video pixel format changed during playback");
            state->pixelFormat = format;
            state->scaler = sws_getCachedContext(state->scaler, state->width, state->height, format,
                state->width, state->height, AV_PIX_FMT_RGBA, SWS_BILINEAR, nullptr, nullptr, nullptr);
            if (state->scaler == nullptr) throw std::runtime_error("Creating video color converter failed");
            auto colorspace = SWS_CS_ITU601;
            const auto sourceSpace = frame->colorspace == AVCOL_SPC_UNSPECIFIED ? state->codec->colorspace : frame->colorspace;
            if (sourceSpace == AVCOL_SPC_BT709) colorspace = SWS_CS_ITU709;
            else if (sourceSpace == AVCOL_SPC_FCC) colorspace = SWS_CS_FCC;
            else if (sourceSpace == AVCOL_SPC_SMPTE240M) colorspace = SWS_CS_SMPTE240M;
            else if (sourceSpace == AVCOL_SPC_BT2020_NCL) colorspace = SWS_CS_BT2020;
            else if (sourceSpace == AVCOL_SPC_BT2020_CL)
                throw std::runtime_error("BT.2020 constant-luminance video is unsupported");
            else if (sourceSpace != AVCOL_SPC_UNSPECIFIED && sourceSpace != AVCOL_SPC_BT470BG &&
                sourceSpace != AVCOL_SPC_SMPTE170M && sourceSpace != AVCOL_SPC_RGB)
                throw std::runtime_error("Unsupported video color matrix");
            // Unspecified YUV uses BT.601 limited range, as for SD video.
            const auto* coefficients = sws_getCoefficients(colorspace);
            const auto* descriptor = av_pix_fmt_desc_get(format);
            const auto sourceRange = frame->color_range == AVCOL_RANGE_UNSPECIFIED ? state->codec->color_range : frame->color_range;
            const auto fullRange = sourceRange == AVCOL_RANGE_JPEG ||
                (descriptor != nullptr && (descriptor->flags & AV_PIX_FMT_FLAG_RGB) != 0);
            if (sws_setColorspaceDetails(state->scaler, coefficients, fullRange ? 1 : 0,
                    coefficients, 1, 0, 1 << 16, 1 << 16) < 0)
                throw std::runtime_error("Configuring video color conversion failed");
            std::uint8_t* destination[] = {pixels.data(), nullptr, nullptr, nullptr};
            const int strides[] = {state->width * 4, 0, 0, 0};
            if (sws_scale(state->scaler, frame->data, frame->linesize, 0, state->height, destination, strides) != state->height)
                throw std::runtime_error("Converting video frame failed");
            for (std::size_t i = 3; i < pixels.size(); i += 4) pixels[i] = 255;
            const auto timeBase = av_q2d(state->format->streams[state->stream]->time_base);
            const auto timestamp = frame->best_effort_timestamp;
            const auto pts = timestamp == AV_NOPTS_VALUE ? std::numeric_limits<double>::quiet_NaN() : timestamp * timeBase;
            const auto duration = frame->duration > 0 ? frame->duration * timeBase : 0.0;
            info = normalizeVideoTimestamp(state->timing, pts, duration);
            av_frame_unref(frame);
            return true;
        }
        if (result == AVERROR_EOF) return false;
        if (result != AVERROR(EAGAIN)) throw failure("Receiving video frame", result);
        if (state->packetPending)
        {
            result = avcodec_send_packet(state->codec, state->packet);
            if (result == AVERROR(EAGAIN)) throw std::runtime_error("Video decoder made no progress");
            av_packet_unref(state->packet);
            state->packetPending = false;
            if (result < 0) throw failure("Sending video packet", result);
        }
        else if (state->inputEnded)
        {
            if (state->draining) throw std::runtime_error("Video decoder stalled while draining");
            result = avcodec_send_packet(state->codec, nullptr);
            if (result < 0 && result != AVERROR_EOF) throw failure("Draining video decoder", result);
            state->draining = true;
        }
        else
        {
            result = av_read_frame(state->format, state->packet);
            if (result == AVERROR_EOF) state->inputEnded = true;
            else if (result < 0) throw failure("Reading video packet", result);
            else if (state->packet->stream_index == state->stream) state->packetPending = true;
            else av_packet_unref(state->packet);
        }
    }
}

void VideoDecoder::seek(const double seconds)
{
    if (!state->timing.haveOrigin || !std::isfinite(seconds) || seconds < 0)
        throw std::invalid_argument("Invalid video seek");
    const auto timeBase = av_q2d(state->format->streams[state->stream]->time_base);
    const auto timestamp = (state->timing.origin + seconds) / timeBase;
    if (!std::isfinite(timestamp) || timestamp < static_cast<double>(std::numeric_limits<std::int64_t>::min()) ||
        timestamp >= static_cast<double>(std::numeric_limits<std::int64_t>::max()))
        throw std::runtime_error("Video seek timestamp is out of range");
    const auto result = av_seek_frame(state->format, state->stream, static_cast<std::int64_t>(timestamp), AVSEEK_FLAG_BACKWARD);
    if (result < 0) throw failure("Seeking video", result);
    avcodec_flush_buffers(state->codec);
    av_packet_unref(state->packet);
    av_frame_unref(state->frame);
    state->inputEnded = false;
    state->draining = false;
    state->packetPending = false;
    state->timing.previous = 0;
    state->timing.previousDuration = 0;
}

void VideoDecoder::rewind()
{
    const auto start = state->format->streams[state->stream]->start_time;
    const auto result = av_seek_frame(state->format, state->stream, start == AV_NOPTS_VALUE ? 0 : start, AVSEEK_FLAG_BACKWARD);
    if (result < 0) throw failure("Rewinding video", result);
    avcodec_flush_buffers(state->codec);
    av_packet_unref(state->packet);
    av_frame_unref(state->frame);
    state->inputEnded = false;
    state->draining = false;
    state->packetPending = false;
    state->timing.haveOrigin = false;
    state->timing.previous = 0;
    state->timing.previousDuration = 0;
}

} // namespace Ftoy::Video
