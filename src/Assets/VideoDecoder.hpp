#pragma once

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <span>
#include <stop_token>


namespace Ftoy::Assets
{

struct VideoFrameInfo
{
    double pts = 0;
    double duration = 0;
};

class VideoDecoder
{
public:
    explicit VideoDecoder(const std::filesystem::path& path, std::stop_token stop = {});
    ~VideoDecoder();
    VideoDecoder(const VideoDecoder&) = delete;
    VideoDecoder& operator=(const VideoDecoder&) = delete;

    [[nodiscard]] int width() const;
    [[nodiscard]] int height() const;
    [[nodiscard]] std::size_t frameBytes() const;
    [[nodiscard]] double durationHint() const;
    // Returns false only after the decoder has been completely drained.
    bool next(std::span<std::uint8_t> pixels, VideoFrameInfo& info);
    void rewind();
    // The first frame must be read before seeking, to establish the timestamp origin.
    void seek(double seconds);

private:
    struct State;
    std::unique_ptr<State> state;
};

} // namespace Ftoy::Assets
