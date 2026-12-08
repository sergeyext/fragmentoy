#pragma once

#include <cstddef>


namespace Ftoy::Audio
{
static constexpr int sampleRate = 44100;
static constexpr int channelCount = 2;
static constexpr int framesPerBlock = 1024;
static constexpr int textureWidth = 256;
static constexpr int textureHeight = framesPerBlock / textureWidth;
static constexpr int readbackSlotCount = 4;
static constexpr int targetQueuedFrames = 3072;
static constexpr int queueCapacityFrames = 8192;
static constexpr std::size_t blockBytes = framesPerBlock * channelCount * sizeof(float);

static_assert(framesPerBlock % textureWidth == 0);
static_assert(targetQueuedFrames <= queueCapacityFrames);
static_assert(framesPerBlock <= queueCapacityFrames);
} // namespace Ftoy::Audio
