// Pseudo Scaler 86 - Top Speed sound board: Z80 + YM2151 + MSM5205 + TC0140SYT.
//
// Memory map (Z80, MAME topspeed.c):
//   0000-3fff ROM          4000-7fff banked ROM (bank from the YM2151 CT pins)
//   8000-8fff RAM          9000-9001 YM2151
//   a000 TC0140SYT port    a001 TC0140SYT comm
//   b000 MSM5205 start (sample address high byte)   b800 MSM5205 stop
//
// The YM2151 runs at 4 MHz (62.5 kHz output); its timer IRQ drives the
// sound driver. The MSM5205 plays 4-bit ADPCM at 8 kHz from the sample ROM.
// The cabinet is mono: YM2151 left + right at 0.3 each, ADPCM at 0.6 (MAME).
#pragma once
#include <cstdint>
#include <memory>
#include <vector>

#include "machines/taitoz/chips.h"

extern "C" {
#include "z80.h"
}

namespace vp::topspeed {

// OKI MSM5205 ADPCM decoder (4-bit, 12-bit output).
class MSM5205 {
public:
    void reset() { signal_ = 0; step_ = 0; data_ = 0; reset_ = false; }
    void set_reset(bool r) { reset_ = r; }
    void data_w(uint8_t d) { data_ = d & 15; }
    // One VCK tick: decode the latched nibble.
    void clock();
    int output() const { return signal_ * 16; } // 16-bit range
    void save(StateWriter& w) const { w.put(signal_); w.put(step_); w.put(data_); w.put(reset_); }
    void load(StateReader& r) { r.get(signal_); r.get(step_); r.get(data_); r.get(reset_); }

private:
    int signal_ = 0, step_ = 0;
    uint8_t data_ = 0;
    bool reset_ = false;
};

class TopSpeedSound {
public:
    static constexpr int Z80_CLOCK = 4000000;
    static constexpr int YM_CLOCK = 4000000;
    static constexpr int MSM_RATE = 8000;   // 384 kHz / 48

    TopSpeedSound();
    ~TopSpeedSound();

    void attach(const std::vector<uint8_t>* program, const std::vector<uint8_t>* adpcm, taitoz::TC0140SYT* syt);
    void reset();
    void run(int z80_cycles);

    int sample_rate() const { return YM_CLOCK / 64; }
    void take_samples(std::vector<int16_t>& out);

    void set_reset_line(bool asserted);
    void nmi() { z80_gen_nmi(&z_); }

    std::vector<uint8_t> save() const;
    bool load(const std::vector<uint8_t>& data);

private:
    struct YM;
    friend struct YM;
    static uint8_t rd(void* u, uint16_t a);
    static void wr(void* u, uint16_t a, uint8_t v);
    void advance(int clocks);
    void msm_vck();

    z80 z_{};
    std::unique_ptr<YM> ym_;
    const std::vector<uint8_t>* prog_ = nullptr;
    const std::vector<uint8_t>* adpcm_ = nullptr;
    taitoz::TC0140SYT* syt_ = nullptr;
    uint8_t ram_[0x1000] = {};
    int bank_ = 0;
    int budget_ = 0;          // Z80 cycles owed (negative: overshoot carried)
    bool in_reset_ = false;
    int64_t ym_frac_ = 0;      // YM clocks toward the next output sample (64 per sample)
    int64_t msm_frac_ = 0;     // YM clocks toward the next MSM5205 VCK (500 per tick)
    MSM5205 msm_;
    int adpcm_pos_ = 0;
    int adpcm_data_ = -1;
    std::vector<int16_t> out_;
};

} // namespace vp::topspeed
