#ifndef CORE_LIBS_PRX_LIBSCEVIDEOOUT_INCLUDE_FRAMESTATS_HPP
#define CORE_LIBS_PRX_LIBSCEVIDEOOUT_INCLUDE_FRAMESTATS_HPP

// Frame times behind the performance overlay. The same file is used by every game of this family, so
// the numbers mean the same everywhere: lows are the average of the slowest 1% and 0.1% of the frames
// of the last minute, shown after ten seconds. A pause of a quarter of a second or more is loading:
// counting starts over, or the lows would describe the loading for a minute.

#include <algorithm>
#include <cstddef>
#include <functional>
#include <vector>

class FrameStats {
public:
    struct Summary {
        double fps = 0, frameMs = 0, low1 = 0, low01 = 0, worstMs = 0;
        bool lowsReady = false;
    };

    void Add(double nowMs, double frameMs) {
        if (frameMs <= 0) return;
        if (frameMs >= 250) return frames.clear();
        frames.push_back({nowMs, frameMs});
        std::size_t old = 0;
        while (old < frames.size() && nowMs - frames[old].at > 60000) ++old;
        // dropped in blocks, so a frame costs next to nothing
        if (old > 256) frames.erase(frames.begin(), frames.begin() + static_cast<std::ptrdiff_t>(old));
    }

    Summary Get(double nowMs) const {
        Summary s;
        double sum = 0;
        int count = 0;
        for (auto f = frames.rbegin(); f != frames.rend() && nowMs - f->at <= 1000; ++f) {
            sum += f->ms;
            ++count;
            s.worstMs = std::max(s.worstMs, f->ms);
        }
        if (count == 0) return s;
        s.frameMs = sum / count;
        s.fps = 1000 / s.frameMs;
        if (nowMs - frames.front().at < 10000) return s;
        std::vector<double> times;
        times.reserve(frames.size());
        for (const auto& f : frames) times.push_back(f.ms);
        std::sort(times.begin(), times.end(), std::greater<>());
        const auto low = [&](double share) {
            const auto n = std::max<std::size_t>(1, static_cast<std::size_t>(static_cast<double>(times.size()) * share));
            double total = 0;
            for (std::size_t i = 0; i < n; ++i) total += times[i];
            return 1000 * static_cast<double>(n) / total;
        };
        s.low1 = low(0.01);
        s.low01 = low(0.001);
        s.lowsReady = true;
        return s;
    }

    // The newest count frame times, oldest first.
    std::vector<float> Recent(std::size_t count) const {
        const auto from = frames.size() > count ? frames.size() - count : 0;
        std::vector<float> result;
        for (auto i = from; i < frames.size(); ++i) result.push_back(static_cast<float>(frames[i].ms));
        return result;
    }

private:
    struct Frame { double at, ms; };
    std::vector<Frame> frames;
};

#endif
