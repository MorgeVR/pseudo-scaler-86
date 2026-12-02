// Pseudo Scaler 86 - Pole Position sound, after MAME's polepos_a / namco
// sound devices (BSD-3): the 8-voice Namco WSG, the engine sample player
// with its three op-amp filters, and the discrete circuits behind the
// 54XX (explosions, skids) and 52XX (speech) DACs, run at 48 kHz.
#pragma once
#include <cstdint>
#include <vector>

#include "core/state.h"

namespace vp::namco {

// MAME filter2: biquad with the analogue prototypes used by polepos_a
struct Filter2 {
    double a1 = 0, a2 = 0, b0 = 0, b1 = 0, b2 = 0;
    double x0 = 0, x1 = 0, x2 = 0, y0 = 0, y1 = 0, y2 = 0;
    enum Type { LowPass, HighPass, BandPass };
    void setup(int rate, Type type, double fc, double d, double gain);
    void opamp_m_bandpass(int rate, double r1, double r2, double r3, double c1, double c2);
    double step(double x)
    {
        x0 = x;
        y0 = -a1 * y1 - a2 * y2 + b0 * x0 + b1 * x1 + b2 * x2;
        x2 = x1; x1 = x0; y2 = y1; y1 = y0;
        return y0;
    }
    void clear() { x0 = x1 = x2 = y0 = y1 = y2 = 0; }
};

class PolePosSound {
public:
    static constexpr int RATE = 48000;
    void attach(const std::vector<uint8_t>* wave_prom, const std::vector<uint8_t>* engine_rom);
    void reset();

    // WSG registers (Z80 0x83c0-0x83ff)
    uint8_t wsg_r(int off) const { return regs_[off & 0x3f]; }
    void wsg_w(int off, uint8_t v);
    void sound_enable(bool on) { enable_ = on; if (!on) { engine_lsb_ = engine_msb_ = 0; engine_on_ = false; } }
    void engine_lsb(uint8_t v) { engine_lsb_ = v & 62; engine_on_ = v & 1; }
    void engine_msb(uint8_t v) { engine_msb_ = v & 63; }
    // 4-bit DAC values from the 54XX (three outputs) and 52XX
    void dac54(int which, int v) { dac54_[which] = v & 15; }
    void dac52(int v) { dac52_ = v & 15; }

    // one 48 kHz stereo sample
    void sample(int16_t& l, int16_t& r);

    void save(StateWriter& w) const;
    void load(StateReader& r);

private:
    struct Voice { uint32_t freq = 0, counter = 0; int vol[4] = {}; int wave = 0; };
    const std::vector<uint8_t>* wave_ = nullptr;
    const std::vector<uint8_t>* engine_ = nullptr;
    uint8_t regs_[0x40] = {};
    Voice v_[8];
    bool enable_ = true;
    uint8_t engine_lsb_ = 0, engine_msb_ = 0;
    bool engine_on_ = false;
    uint32_t engine_pos_ = 0;
    Filter2 eng_[3];
    int dac54_[3] = {}, dac52_ = 0;
    Filter2 ch_[3], hp52_, lp52_;
    double dc_l_ = 0, dc_r_ = 0;
};

} // namespace vp::namco
