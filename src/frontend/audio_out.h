// Pseudo Scaler 86 - audio output helper: resamples the game's stereo stream
// to the device rate and keeps the device queue near a target latency by
// nudging the resampling ratio (so audio never drifts from video timing).
#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>

namespace vp {

class AudioResampler {
public:
    void configure(int in_rate, int out_rate)
    {
        in_rate_ = in_rate;
        out_rate_ = out_rate;
        pos_ = 0.0;
        prev_[0] = prev_[1] = 0;
    }

    // queued_frames: frames waiting in the device; target_frames: desired latency.
    void process(const std::vector<int16_t>& in, std::vector<int16_t>& out, int queued_frames, int target_frames,
                 float volume)
    {
        if (in.empty() || in_rate_ <= 0) return;
        // proportional control, limited to +-0.5 % so pitch change is inaudible
        const double err = double(queued_frames - target_frames) / double(std::max(target_frames, 1));
        const double adjust = std::clamp(err * 0.005, -0.005, 0.005);
        const double step = double(in_rate_) / double(out_rate_) * (1.0 + adjust);

        const size_t frames = in.size() / 2;
        // pos_ is in input frames relative to in[0]; index -1 is prev_
        auto sample = [&](long i, int ch) -> double {
            return i < 0 ? prev_[ch] : in[size_t(i) * 2 + size_t(ch)];
        };
        // pos_ runs from -1 (the last frame of the previous block) upward
        for (;;) {
            const double fl = std::floor(pos_);
            const long i = long(fl);
            if (i + 1 >= long(frames)) break;
            const double frac = pos_ - fl;
            for (int ch = 0; ch < 2; ++ch) {
                const double v = sample(i, ch) * (1.0 - frac) + sample(i + 1, ch) * frac;
                out.push_back(int16_t(std::clamp(v * volume, -32768.0, 32767.0)));
            }
            pos_ += step;
        }
        pos_ -= double(frames);
        prev_[0] = in[(frames - 1) * 2];
        prev_[1] = in[(frames - 1) * 2 + 1];
        if (pos_ < -1.0) pos_ = -1.0;
    }

private:
    int in_rate_ = 0, out_rate_ = 48000;
    double pos_ = 0.0;
    int16_t prev_[2] = {0, 0};
};

} // namespace vp
