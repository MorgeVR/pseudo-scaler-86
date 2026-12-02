#include <vector>
#include <cstdint>
#include "machines/namco/polepos_sound.h"

#include <algorithm>
#include <cmath>

namespace vp::namco {

static constexpr double PI = 3.14159265358979323846;

void Filter2::setup(int rate, Type type, double fc, double d, double gain)
{
    const double two_over_T = 2.0 * rate;
    const double tt2 = two_over_T * two_over_T;
    const double w = rate * 2.0 * std::tan(PI * fc / rate);
    const double w2 = w * w;
    const double den = tt2 + d * w * two_over_T + w2;
    a1 = 2.0 * (-tt2 + w2) / den;
    a2 = (tt2 - d * w * two_over_T + w2) / den;
    switch (type) {
        case LowPass: b0 = b2 = w2 / den; b1 = 2.0 * b0; break;
        case BandPass: b0 = d * w * two_over_T / den; b1 = 0; b2 = -b0; break;
        case HighPass: b0 = b2 = tt2 / den; b1 = -2.0 * b0; break;
    }
    b0 *= gain; b1 *= gain; b2 *= gain;
    clear();
}

void Filter2::opamp_m_bandpass(int rate, double r1, double r2, double r3, double c1, double c2)
{
    double r_in, gain;
    if (r2 == 0) { gain = 1; r_in = r1; }
    else { gain = r2 / (r1 + r2); r_in = 1.0 / (1.0 / r1 + 1.0 / r2); }
    const double fc = 1.0 / (2 * PI * std::sqrt(r_in * r3 * c1 * c2));
    const double d = (c1 + c2) / std::sqrt(r3 / r_in * c1 * c2);
    gain *= -r3 / r_in * c2 / (c1 + c2);
    setup(rate, BandPass, fc, d, gain);
}

// --- discrete component values (MAME polepos_a.cpp)
static double res_k(double v) { return v * 1000.0; }
static constexpr double CAP_U = 1e-6;
static const double R54[4] = {47e3, 22e3, 10e3, 4.7e3};
static const double R52[4] = {100e3, 47e3, 22e3, 10e3};
static double dac_r(const double (&r)[4]) { double g = 0; for (double x : r) g += 1.0 / x; return 1.0 / g; }
static double dac_v(const double (&r)[4], int v)
{
    double g = 0, s = 0;
    for (int i = 0; i < 4; ++i) { g += 1.0 / r[i]; if (v & (1 << i)) s += 1.0 / r[i]; }
    return 4.0 * s / g; // 4 V supply
}
static constexpr double VREF = 5.0 * (1000.0 / (1500.0 + 1000.0));

// engine volume table
static double eng_volume(int slot)
{
    const double r166 = 1000, r167 = 2200, r168 = 4700, sh = 1.0 / (1.0 / r166 + 1.0 / 250);
    const double a = (slot & 4) ? r168 : sh, b = (slot & 2) ? r167 : sh, c = (slot & 1) ? r166 : sh;
    return (a + b + c + 2200) / 10000;
}

void PolePosSound::attach(const std::vector<uint8_t>* wave_prom, const std::vector<uint8_t>* engine_rom)
{
    wave_ = wave_prom;
    engine_ = engine_rom;
}

void PolePosSound::reset()
{
    std::fill(std::begin(regs_), std::end(regs_), 0);
    for (auto& v : v_) v = Voice{};
    enable_ = true;
    engine_lsb_ = engine_msb_ = 0;
    engine_on_ = false;
    engine_pos_ = 0;
    eng_[0].opamp_m_bandpass(RATE, res_k(220), res_k(33), res_k(390), 0.01 * CAP_U, 0.01 * CAP_U);
    eng_[1].opamp_m_bandpass(RATE, res_k(150), res_k(22), res_k(330), 0.0047 * CAP_U, 0.0047 * CAP_U);
    eng_[2].setup(RATE, Filter2::HighPass, 950, 1.0 / 0.707, 1);
    const double r54 = dac_r(R54);
    ch_[0].opamp_m_bandpass(RATE, r54 + res_k(22), res_k(12), res_k(120), 0.0022 * CAP_U, 0.0022 * CAP_U); // CHANL1 (54XX_2)
    ch_[1].opamp_m_bandpass(RATE, r54 + res_k(15), res_k(15), res_k(120), 0.022 * CAP_U, 0.022 * CAP_U);   // CHANL2 (54XX_1)
    ch_[2].opamp_m_bandpass(RATE, r54 + res_k(22), res_k(22), res_k(180), 0.047 * CAP_U, 0.047 * CAP_U);   // CHANL3 (54XX_0)
    hp52_.setup(RATE, Filter2::HighPass, 100, 1.0 / 0.3, 1);
    lp52_.setup(RATE, Filter2::LowPass, 1200, 1.0 / 0.8, 1);
    dac54_[0] = dac54_[1] = dac54_[2] = 0;
    dac52_ = 0;
    dc_l_ = dc_r_ = 0;
}

void PolePosSound::wsg_w(int off, uint8_t data)
{
    off &= 0x3f;
    regs_[off] = data;
    const int ch = (off & 0x1f) >> 2;
    Voice& v = v_[ch];
    switch (off & 0x23) {
        case 0x00: case 0x01:
            v.freq = regs_[ch * 4] + (uint32_t(regs_[ch * 4 + 1]) << 8);
            break;
        case 0x23:
            v.wave = data & 7;
            [[fallthrough]];
        case 0x02: case 0x03:
            v.vol[0] = regs_[ch * 4 + 3] >> 4;
            v.vol[1] = regs_[ch * 4 + 3] & 15;
            v.vol[2] = regs_[ch * 4 + 0x23] >> 4;
            v.vol[3] = regs_[ch * 4 + 2] >> 4;
            if (regs_[ch * 4 + 0x23] & 8) v.vol[0] = v.vol[1] = v.vol[2] = v.vol[3] = 0; // 54XX / 52XX selected
            break;
    }
}

void PolePosSound::sample(int16_t& outl, int16_t& outr)
{
    double l = 0, r = 0;
    // --- WSG: WSG clock 48 kHz -> 15 fractional bits per output sample
    if (enable_ && wave_ && !wave_->empty()) {
        int sl = 0, sr = 0;
        for (Voice& v : v_) {
            if (v.vol[0] | v.vol[1] | v.vol[2] | v.vol[3]) {
                const int pos = (v.counter >> 15) & 0x1f;
                const int w = ((*wave_)[size_t((v.wave << 5) + pos) & 0xff] & 0x0f) - 8;
                sl += w * (v.vol[0] + v.vol[2]); // front + rear left
                sr += w * (v.vol[1] + v.vol[3]);
            }
            v.counter += v.freq;
        }
        l += sl / 1024.0 * 0.8 * 0.6;
        r += sr / 1024.0 * 0.8 * 0.6;
    }
    // --- engine
    if (engine_on_ && engine_ && engine_->size() >= 0x4000) {
        const uint32_t clock = (3072000u / 16) * ((engine_msb_ + 1u) * 64 + engine_lsb_ + 1) / (64 * 64);
        const uint32_t step = uint32_t((uint64_t(clock) << 12) / RATE);
        const int slot = (engine_msb_ >> 3) & 7;
        const double vol = eng_volume(slot);
        const double x = (3.4 / 255 * (*engine_)[size_t(slot * 0x800 + ((engine_pos_ >> 12) & 0x7ff))] - 2) * vol;
        const double rf[3] = {res_k(4.7), res_k(7.5), res_k(10)};
        const double rt = 1.0 / (1.0 / rf[0] + 1.0 / rf[1] + 1.0 / rf[2]);
        double i = 0;
        for (int k = 0; k < 3; ++k) {
            double y = eng_[k].step(x);
            y = std::clamp(y, -2.0, 1.5);
            i += y / rf[k];
        }
        const double e = i * rt / 2 * 0.9 * 0.77;
        l += e;
        r += e;
        engine_pos_ += step;
    } else {
        for (auto& f : eng_) f.step(0);
    }
    // --- 54XX channels and 52XX speech (discrete; 0 V = vRef)
    {
        const int idx[3] = {2, 1, 0};
        double d = 0;
        for (int k = 0; k < 3; ++k) {
            double y = ch_[k].step(dac_v(R54, dac54_[idx[k]]) - VREF);
            y = std::clamp(y, -VREF, 5.0 - 1.5 - VREF);
            d += y;
        }
        double s = dac_v(R52, dac52_) - VREF;
        s = lp52_.step(hp52_.step(s)) * 0.5;
        s = std::clamp(s, 0.0, 5.0 - 1.5 - VREF);
        d += s;
        // MAME: discrete output x 32767/2, at 0.9 to each side
        const double dv = d * 0.5 * 0.9 * 0.6;
        l += dv;
        r += dv;
    }
    // remove DC offsets
    dc_l_ += (l - dc_l_) * 0.0005;
    dc_r_ += (r - dc_r_) * 0.0005;
    l -= dc_l_;
    r -= dc_r_;
    outl = int16_t(std::clamp(l * 32767.0, -32768.0, 32767.0));
    outr = int16_t(std::clamp(r * 32767.0, -32768.0, 32767.0));
}

void PolePosSound::save(StateWriter& w) const
{
    w.bytes(regs_, sizeof regs_);
    w.bytes(v_, sizeof v_);
    w.put(enable_); w.put(engine_lsb_); w.put(engine_msb_); w.put(engine_on_); w.put(engine_pos_);
    w.bytes(eng_, sizeof eng_);
    w.bytes(dac54_, sizeof dac54_); w.put(dac52_);
    w.bytes(ch_, sizeof ch_); w.put(hp52_); w.put(lp52_); w.put(dc_l_); w.put(dc_r_);
}

void PolePosSound::load(StateReader& r)
{
    r.bytes(regs_, sizeof regs_);
    r.bytes(v_, sizeof v_);
    r.get(enable_); r.get(engine_lsb_); r.get(engine_msb_); r.get(engine_on_); r.get(engine_pos_);
    r.bytes(eng_, sizeof eng_);
    r.bytes(dac54_, sizeof dac54_); r.get(dac52_);
    r.bytes(ch_, sizeof ch_); r.get(hp52_); r.get(lp52_); r.get(dc_l_); r.get(dc_r_);
}

} // namespace vp::namco
