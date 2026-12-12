#include <algorithm>
#include <cmath>
#include <limits>
#include <stdexcept>

#include "VideoQueue.hpp"


namespace Ftoy::Assets
{

VideoQueue::VideoQueue(const std::filesystem::path& path) : VideoQueue(path, {})
{
}

VideoQueue::VideoQueue(const std::filesystem::path& path, const Hooks hooks) : hooks(hooks)
{
    worker = std::jthread([this, path](const std::stop_token stop) { run(path, stop); });
}

VideoQueue::~VideoQueue()
{
    {
        std::lock_guard lock(mutex);
        stopping = true;
    }
    worker.request_stop();
    changed.notify_all();
    if (worker.joinable()) worker.join();
}

int VideoQueue::width() const
{
    std::lock_guard lock(mutex);
    return videoWidth;
}

int VideoQueue::height() const
{
    std::lock_guard lock(mutex);
    return videoHeight;
}

bool VideoQueue::initialized() const
{
    std::lock_guard lock(mutex);
    return initializationDone;
}

bool VideoQueue::waitUntilInitialized()
{
    std::unique_lock lock(mutex);
    changed.wait(lock, [&] { return initializationDone || !failure.empty() || stopping; });
    return initializationDone && failure.empty();
}

bool VideoQueue::acquire(const double target, Frame& result)
{
    std::lock_guard lock(mutex);
    auto selected = slots.size();
    for (std::size_t i = 0; i < slots.size(); ++i)
    {
        const auto& slot = slots[i];
        if (slot.ownership == Ownership::Ready && slot.generation == generation && slot.absoluteTime <= target &&
            (selected == slots.size() || slot.absoluteTime > slots[selected].absoluteTime ||
                (slot.absoluteTime == slots[selected].absoluteTime && slot.sequence > slots[selected].sequence))) selected = i;
    }
    if (selected == slots.size()) return false;
    auto& best = slots[selected];
    for (auto& slot : slots)
        if (slot.ownership == Ownership::Ready && slot.generation == generation && slot.absoluteTime <= best.absoluteTime &&
            &slot != &best) slot.ownership = Ownership::Free;
    best.ownership = Ownership::Reading;
    result = {best.pixels, best.frame.pts, best.absoluteTime, best.generation, best.sequence, selected};
    changed.notify_all();
    return true;
}

bool VideoQueue::acquireFirst(Frame& result)
{
    std::lock_guard lock(mutex);
    auto selected = slots.size();
    for (std::size_t i = 0; i < slots.size(); ++i)
    {
        const auto& slot = slots[i];
        if (slot.ownership == Ownership::Ready && slot.generation == generation &&
            (selected == slots.size() || slot.sequence < slots[selected].sequence)) selected = i;
    }
    if (selected == slots.size()) return false;
    auto& first = slots[selected];
    first.ownership = Ownership::Reading;
    result = {first.pixels, first.frame.pts, first.absoluteTime, first.generation, first.sequence, selected};
    return true;
}

void VideoQueue::release(const Frame& frame)
{
    std::lock_guard lock(mutex);
    if (frame.slot >= slots.size() || slots[frame.slot].ownership != Ownership::Reading ||
        slots[frame.slot].generation != frame.generation)
        throw std::logic_error("Invalid video frame release");
    slots[frame.slot].ownership = Ownership::Free;
    changed.notify_all();
}

bool VideoQueue::waitUntilFull()
{
    std::unique_lock lock(mutex);
    changed.wait(lock, [&] {
        return !failure.empty() || std::ranges::none_of(slots, [](const auto& slot) {
            return slot.ownership == Ownership::Free || slot.ownership == Ownership::Writing;
        });
    });
    return failure.empty();
}

bool VideoQueue::waitForTarget(const double target)
{
    if (!std::isfinite(target) || target < 0) throw std::invalid_argument("Invalid video target time");
    std::unique_lock lock(mutex);
    for (;;)
    {
        if (!failure.empty()) return false;
        if (std::ranges::any_of(slots, [&](const auto& slot) {
                return slot.ownership == Ownership::Ready && slot.generation == generation && slot.absoluteTime > target;
            })) return true;
        auto latest = slots.size();
        auto occupied = std::size_t {0};
        for (std::size_t i = 0; i < slots.size(); ++i)
        {
            const auto& slot = slots[i];
            if (slot.ownership != Ownership::Free) ++occupied;
            if (slot.ownership == Ownership::Ready && slot.generation == generation && slot.absoluteTime <= target &&
                (latest == slots.size() || slot.absoluteTime > slots[latest].absoluteTime ||
                    (slot.absoluteTime == slots[latest].absoluteTime && slot.sequence > slots[latest].sequence))) latest = i;
        }
        if (occupied == slots.size() && latest != slots.size())
        {
            auto discarded = false;
            for (std::size_t i = 0; i < slots.size(); ++i)
                if (i != latest && slots[i].ownership == Ownership::Ready && slots[i].generation == generation &&
                    slots[i].absoluteTime <= target)
                {
                    slots[i].ownership = Ownership::Free;
                    discarded = true;
                }
            if (discarded) changed.notify_all();
        }
        changed.wait(lock);
    }
}

bool VideoQueue::waitUntilProducerBlocked()
{
    std::unique_lock lock(mutex);
    changed.wait(lock, [&] { return producerBlocked || !failure.empty(); });
    return failure.empty();
}

void VideoQueue::reset(const double target)
{
    if (!std::isfinite(target) || target < 0) throw std::invalid_argument("Invalid video seek time");
    std::lock_guard lock(mutex);
    ++generation;
    resetTarget = target;
    for (auto& slot : slots)
        if (slot.ownership == Ownership::Ready) slot.ownership = Ownership::Free;
    changed.notify_all();
}

std::string VideoQueue::error() const
{
    std::lock_guard lock(mutex);
    return failure;
}

void VideoQueue::run(const std::filesystem::path& path, const std::stop_token stop)
{
    try
    {
        if (hooks.onInitializing != nullptr) hooks.onInitializing(hooks.context);
        VideoDecoder decoder(path, stop);
        for (auto& slot : slots) slot.pixels.resize(decoder.frameBytes());
        {
            std::lock_guard lock(mutex);
            videoWidth = decoder.width();
            videoHeight = decoder.height();
            initializationDone = true;
        }
        changed.notify_all();
        auto activeGeneration = std::uint64_t {0};
        auto target = 0.0;
        auto epoch = 0.0;
        auto lastPts = 0.0;
        auto delta = 0.0;
        auto lastDuration = 0.0;
        auto haveFrame = false;
        auto producerCursor = std::size_t {0};
        auto sequence = std::uint64_t {0};
        auto knownDuration = 0.0;
        auto mustSeek = false;
        for (;;)
        {
            std::unique_lock lock(mutex);
            producerBlocked = std::ranges::none_of(slots, [](const auto& slot) {
                return slot.ownership == Ownership::Free;
            }) && generation == activeGeneration;
            if (producerBlocked) changed.notify_all();
            changed.wait(lock, [&] {
                return stopping || generation != activeGeneration || std::ranges::any_of(slots, [](const auto& slot) {
                    return slot.ownership == Ownership::Free;
                });
            });
            producerBlocked = false;
            if (stopping) return;
            if (generation != activeGeneration)
            {
                activeGeneration = generation;
                target = resetTarget;
                epoch = knownDuration > 0 ? std::floor(target / knownDuration) * knownDuration : 0;
                mustSeek = knownDuration > 0 && target > epoch;
                lastPts = 0;
                delta = 0;
                lastDuration = 0;
                haveFrame = false;
                const auto seekGeneration = activeGeneration;
                lock.unlock();
                try { decoder.rewind(); }
                catch (const std::exception& exception)
                {
                    lock.lock();
                    if (seekGeneration == generation)
                    {
                        failure = exception.what();
                        lock.unlock();
                        changed.notify_all();
                        return;
                    }
                    lock.unlock();
                }
                continue;
            }
            auto index = producerCursor;
            while (slots[index].ownership != Ownership::Free) index = (index + 1) % slots.size();
            producerCursor = (index + 1) % slots.size();
            auto it = slots.begin() + static_cast<std::ptrdiff_t>(index);
            it->ownership = Ownership::Writing;
            const auto reservedGeneration = activeGeneration;
            lock.unlock();
            VideoFrameInfo frame;
            auto decoded = false;
            try
            {
                if (hooks.onReserved != nullptr) hooks.onReserved(hooks.context);
                auto cancelledProbe = false;
                if (target > 0 && knownDuration <= 0 && decoder.durationHint() > 0)
                {
                    VideoFrameInfo first;
                    if (!decoder.next(it->pixels, first)) throw std::runtime_error("Video contains no frames");
                    if (hooks.onDecoded != nullptr) hooks.onDecoded(hooks.context, first);
                    const auto tail = std::max(0.0, decoder.durationHint() - 1.0);
                    auto tailSeekSucceeded = true;
                    if (tail > 0)
                    {
                        try { decoder.seek(tail); }
                        catch (const std::runtime_error&) { tailSeekSucceeded = false; }
                    }
                    auto tailFrames = std::size_t {0};
                    auto previous = first.pts;
                    auto last = first.pts;
                    auto lastDuration = first.duration;
                    VideoFrameInfo tailFrame;
                    while (tailSeekSucceeded && decoder.next(it->pixels, tailFrame))
                    {
                        ++tailFrames;
                        if (hooks.onDecoded != nullptr) hooks.onDecoded(hooks.context, tailFrame);
                        previous = last;
                        last = tailFrame.pts;
                        lastDuration = tailFrame.duration;
                        std::lock_guard guard(mutex);
                        if (reservedGeneration != generation || stopping) { cancelledProbe = true; break; }
                    }
                    if (!cancelledProbe)
                    {
                        const auto duration = last + (lastDuration > 0 ? lastDuration : last - previous);
                        if (tailSeekSucceeded && (tail == 0 || tailFrames > 0) &&
                            (lastDuration > 0 || tail == 0 || tailFrames > 1) &&
                            std::isfinite(duration) && duration > 0)
                        {
                            knownDuration = duration;
                            epoch = std::floor(target / duration) * duration;
                        }
                        decoder.rewind();
                        if (knownDuration > 0 && target - epoch > 0)
                        {
                            VideoFrameInfo origin;
                            if (!decoder.next(it->pixels, origin)) throw std::runtime_error("Video contains no frames");
                            try { decoder.seek(target - epoch); }
                            catch (const std::runtime_error&) { decoder.rewind(); }
                        }
                        mustSeek = false;
                    }
                }
                if (!cancelledProbe && mustSeek)
                {
                    VideoFrameInfo origin;
                    if (!decoder.next(it->pixels, origin)) throw std::runtime_error("Video contains no frames");
                    try { decoder.seek(target - epoch); }
                    catch (const std::runtime_error&) { decoder.rewind(); }
                    mustSeek = false;
                }
                if (!cancelledProbe) decoded = decoder.next(it->pixels, frame);
                if (decoded && hooks.onDecoded != nullptr) hooks.onDecoded(hooks.context, frame);
                if (!decoded && !cancelledProbe)
                {
                    const auto duration = lastPts + (lastDuration > 0 ? lastDuration : delta);
                    if (!haveFrame || !std::isfinite(duration) || duration <= 0)
                        throw std::runtime_error("Video has no valid loop duration");
                    knownDuration = duration;
                    epoch += duration;
                    if (target > epoch) epoch += std::floor((target - epoch) / duration) * duration;
                    decoder.rewind();
                    lastPts = 0;
                    delta = 0;
                    lastDuration = 0;
                    haveFrame = false;
                }
                else if (decoded)
                {
                    if (haveFrame && frame.pts > lastPts) delta = frame.pts - lastPts;
                    lastPts = frame.pts;
                    lastDuration = frame.duration;
                    haveFrame = true;
                }
            }
            catch (const std::exception& exception)
            {
                lock.lock();
                it->ownership = Ownership::Free;
                const auto current = reservedGeneration == generation;
                if (current) failure = exception.what();
                lock.unlock();
                changed.notify_all();
                if (current) return;
                continue;
            }
            lock.lock();
            if (!decoded || reservedGeneration != generation)
                it->ownership = Ownership::Free;
            else
            {
                if (target > 0 && epoch + frame.pts <= target)
                    for (auto& older : slots)
                        if (older.ownership == Ownership::Ready && older.generation == generation &&
                            older.absoluteTime <= target) older.ownership = Ownership::Free;
                if (epoch + frame.pts > target) target = 0;
                it->frame = frame;
                it->absoluteTime = epoch + frame.pts;
                it->generation = reservedGeneration;
                it->sequence = ++sequence;
                it->ownership = Ownership::Ready;
            }
            lock.unlock();
            changed.notify_all();
        }
    }
    catch (const std::exception& exception)
    {
        std::lock_guard lock(mutex);
        failure = exception.what();
        changed.notify_all();
    }
}

} // namespace Ftoy::Assets
