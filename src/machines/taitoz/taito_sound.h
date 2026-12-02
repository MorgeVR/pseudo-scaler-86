// Pseudo Scaler 86 - Taito Z-style sound board: Z80 + YM2610 + TC0140SYT (slave side).
//
// Memory map (Z80):
//   0000-3fff ROM          4000-7fff banked ROM (f200 selects)
//   c000-dfff RAM          e000-e003 YM2610
//   e200 TC0140SYT port    e201 TC0140SYT comm
//   e400-e403 pan / volume (front/rear for each YM2610 output channel)
//
// Audio: the YM2610 runs at 8 MHz and produces samples at clock/144
// (55.5 kHz). Samples are produced as emulated time advances, so register
// writes land at the right point in the stream.
#pragma once
#include <cstdint>
#include <memory>
#include <vector>

#include "machines/taitoz/chips.h"

extern "C" {
#include "z80.h"
}

namespace vp::taitoz {

class TaitoSound {
public:
    static constexpr int Z80_CLOCK = 4000000;
    static constexpr int YM_CLOCK = 8000000;

    TaitoSound();
    ~TaitoSound();

    // regions: Z80 program (MAME layout, banks at 0x10000), ADPCM-A, ADPCM-B
    void attach(const std::vector<uint8_t>* program, const std::vector<uint8_t>* adpcm_a,
                const std::vector<uint8_t>* adpcm_b, TC0140SYT* syt);
    void reset();

    // run the Z80 (and YM2610) for 'cycles' Z80 cycles
    void run(int cycles);

    int sample_rate() const { return YM_CLOCK / 144; }

    // Output options (per game, set before running).
    // mono: the cabinet's front and rear speakers each get both chip outputs,
    // so a game may mute one chip side for a while (front/rear balance). With
    // mono the two sides are mixed so headphones never go lopsided.
    bool  mono = false;
    float fm_gain = 1.0f;     // MAME route gain for FM + ADPCM
    // Move produced stereo samples (interleaved L,R) into 'out'.
    void take_samples(std::vector<int16_t>& out);

    void set_reset_line(bool asserted);
    void nmi() { ++counters.nmis; z80_gen_nmi(&z_); }

    // debugging
    uint16_t pc() const { return z_.pc; }
    uint64_t total_cycles() const { return total_cycles_; }
    struct Counters { uint64_t ym_writes = 0, nmis = 0, irqs_taken = 0, comm_reads = 0, timer_fires = 0, irq_rises = 0; } counters;
    int64_t debug_timer(int t) const;
    bool debug_irq() const;

    // save states
    struct State;
    std::vector<uint8_t> save() const;
    bool load(const std::vector<uint8_t>& data);

private:
    struct YM;
    friend struct YM;
    static uint8_t rd(void* u, uint16_t a);
    static void wr(void* u, uint16_t a, uint8_t v);
    void advance_ym(int ym_clocks);

    z80 z_{};
    std::unique_ptr<YM> ym_;
    const std::vector<uint8_t>* prog_ = nullptr;
    TC0140SYT* syt_ = nullptr;
    uint8_t ram_[0x2000] = {};
    int bank_ = 0;
    bool in_reset_ = false;
    float pan_[4] = {1, 1, 1, 1};
    int64_t ym_clock_frac_ = 0;     // YM clocks pending toward the next sample
    std::vector<int16_t> out_;
    uint64_t total_cycles_ = 0;
    int budget_ = 0;          // Z80 cycles owed (negative: overshoot carried)
};

} // namespace vp::taitoz
