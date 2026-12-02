// Pseudo Scaler 86 - WEC Le Mans 24 sound board: Z80 + YM2151 + K007232 +
// K007452 (multiplier / divider), following MAME's wecleman driver and
// k007232 / k007452 devices (BSD-3).
//
// Z80 map: 0000-7fff ROM, 8000-83ff RAM, 9000-9007 K007452, a000 latch from
// the main CPU, b000-b00d K007232, c000-c001 YM2151, f000 sample bank.
// The main CPU interrupts it (HOLD) and can hold it in reset.
#pragma once
#include <cstdint>
#include <memory>
#include <vector>

#include "core/state.h"

extern "C" {
#include "z80.h"
}

namespace vp::konami {

// Konami 007232 2-channel 7-bit PCM player
class K007232 {
public:
    void attach(const std::vector<uint8_t>* rom) { rom_ = rom; }
    void reset();
    void write(int reg, uint8_t v);
    void read(int reg);                         // reading 5 / 11 starts a channel
    void set_volume(int ch, int vol_a, int vol_b) { ch_[ch].vol[0] = vol_a; ch_[ch].vol[1] = vol_b; }
    void set_bank(int bank_a, int bank_b) { ch_[0].bank = uint32_t(bank_a) << 17; ch_[1].bank = uint32_t(bank_b) << 17; }
    uint8_t port_value() const { return reg_[12]; }
    void sample(int& out_a, int& out_b);        // one output sample (clock / 128)
    void save(StateWriter& w) const;
    void load(StateReader& r);

private:
    uint8_t rom_at(int ch, uint32_t a) const
    {
        if (!rom_ || rom_->empty()) return 0x80;
        return (*rom_)[(ch_[ch].bank + (a & 0x1ffff)) % rom_->size()];
    }
    void start(int ch);
    struct Ch { uint32_t addr = 0, start = 0, counter = 0x1000, step = 0, bank = 0; bool play = false; int vol[2] = {0, 0}; };
    const std::vector<uint8_t>* rom_ = nullptr;
    Ch ch_[2];
    uint8_t reg_[16] = {};
};

class WecSound {
public:
    static constexpr int CLOCK = 3579545; // Z80, YM2151 and K007232

    WecSound();
    ~WecSound();
    void attach(const std::vector<uint8_t>* program, const std::vector<uint8_t>* samples);
    void reset();
    void run(int z80_cycles);
    int sample_rate() const { return CLOCK / 64; }
    void take_samples(std::vector<int16_t>& out);

    // from the main CPU
    void latch_w(uint8_t v) { latch_ = v; }
    void irq() { z80_gen_int(&z_, 0xff); }
    void set_reset_line(bool asserted);

    std::vector<uint8_t> save() const;
    bool load(const std::vector<uint8_t>& data);

private:
    struct YM;
    friend struct YM;
    static uint8_t rd(void* u, uint16_t a);
    static void wr(void* u, uint16_t a, uint8_t v);
    void advance(int clocks);
    void init_z80();

    z80 z_{};
    std::unique_ptr<YM> ym_;
    const std::vector<uint8_t>* prog_ = nullptr;
    K007232 pcm_;
    uint8_t ram_[0x400] = {};
    uint8_t latch_ = 0;
    uint8_t math_[6] = {};
    uint16_t mul_ = 0, quot_ = 0, rem_ = 0;
    bool in_reset_ = false;
    int budget_ = 0;
    int64_t ym_frac_ = 0;
    int pcm_l_ = 0, pcm_r_ = 0;
    bool pcm_phase_ = false;
    float dc_ = 0.0f;
    std::vector<int16_t> out_;
};

} // namespace vp::konami
