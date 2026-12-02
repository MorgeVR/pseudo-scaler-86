// Pseudo Scaler 86 - Sega System 32 sound board, after MAME's segas32
// driver and rf5c68 device (BSD-3): Z80 (8.05 MHz), two YM3438 (ymfm) and
// an RF5C68 PCM chip with 64 KB of wave RAM; a small interrupt controller
// between the Z80, the YM3438 timer and the V60; 8 KB of RAM shared with
// the V60.
#pragma once
#include <cstdint>
#include <functional>
#include <memory>
#include <vector>

#include "core/state.h"

extern "C" {
#include "z80.h"
}

namespace vp::sega {

class RF5C68 {
public:
    void reset();
    void reg_w(int off, uint8_t v);
    uint8_t mem_r(int off) const { return ram_[size_t((wbank_ | off) & 0xffff)]; }
    void mem_w(int off, uint8_t v) { ram_[size_t((wbank_ | off) & 0xffff)] = v; }
    void sample(int& l, int& r);
    void save(StateWriter& w) const;
    void load(StateReader& r);

private:
    struct Chan { uint8_t enable = 0, env = 0, pan = 0, start = 0; uint32_t addr = 0; uint16_t step = 0, loopst = 0; };
    Chan ch_[8];
    uint8_t cbank_ = 0, enable_ = 0;
    uint16_t wbank_ = 0;
    uint8_t ram_[0x10000] = {};
};

class S32Sound {
public:
    static constexpr int CLOCK = 8053975;            // 32.2159 MHz / 4: Z80 and YM3438
    static constexpr int RATE = CLOCK / 144;         // YM3438 output rate

    S32Sound();
    ~S32Sound();
    void attach(const std::vector<uint8_t>* rom);
    void reset();
    void set_reset_line(bool asserted);
    void run(int cycles);
    void set_audio(bool on) { audio_ = on; }           // the second board's sound is not played
    void take_samples(std::vector<int16_t>& out);

    // V60 side
    uint8_t shared_r(int off) const { return shared_[off & 0x1fff]; }
    void shared_w(int off, uint8_t v) { shared_[off & 0x1fff] = v; }
    void v60_irq() { signal_irq(1); }                 // SOUND_IRQ_V60
    std::function<void()> on_v60_irq;                 // Z80 asks the V60 for attention

    std::vector<uint8_t> save() const;
    bool load(const std::vector<uint8_t>& data);

private:
    struct YM;
    static uint8_t rd(void* u, uint16_t a);
    static void wr(void* u, uint16_t a, uint8_t v);
    static uint8_t in(z80* z, uint8_t port);
    static void out(z80* z, uint8_t port, uint8_t v);
    void init_z80();
    void signal_irq(int which);
    void clear_irq(int which);
    void update_irq();
    void advance(int cycles);

    z80 z_{};
    const std::vector<uint8_t>* rom_ = nullptr;
    std::unique_ptr<YM> ym_[2];
    RF5C68 pcm_;
    uint8_t shared_[0x2000] = {};
    uint8_t irq_control_[4] = {};
    uint8_t irq_input_ = 0;
    bool irq_line_ = false;
    uint8_t irq_vector_ = 0;
    uint8_t dummy_ = 0;
    uint16_t bank_ = 0;
    bool in_reset_ = true;
    bool audio_ = true;
    int budget_ = 0;
    int ym_acc_ = 0;
    int64_t pcm_acc_ = 0;
    int pcm_l_ = 0, pcm_r_ = 0, pcm_pl_ = 0, pcm_pr_ = 0;
    std::vector<int16_t> out_;
};

} // namespace vp::sega
