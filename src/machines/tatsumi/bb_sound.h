// Pseudo Scaler 86 - Buggy Boy sound board (Tatsumi TC033A; TC043 for Junior).
//
// A Z80 at 3.75 MHz with 2 KB of RAM (also visible to the main CPU), two
// YM2149s, an 8253 timer whose first two channels clock the player's and
// the opponents' engine noise through 4-bit resistor networks, an 8255 for
// coins and switches (TC033A only), and a CD4006/4040 noise source for the
// tyre screech. The Z80 interrupts itself at ZCLK / 16384 and can request
// an extra interrupt by writing to a latch.
//
// Mixing follows the cabinet wiring as described in MAME's tx1 sound driver
// (audio/tx1.c): YM IC19 on the left, YM IC24 on the right, engines and
// screech on both, front gains switched by YM port bits.
#pragma once
#include <cstdint>
#include <memory>
#include <vector>

#include "core/state.h"

extern "C" {
#include "z80.h"
}

namespace vp::tatsumi {

class BBSound {
public:
    static constexpr int ZCLK = 7500000;          // 15 MHz / 2
    static constexpr int Z80_CLOCK = ZCLK / 2;    // 3.75 MHz
    static constexpr int YM_CLOCK = ZCLK / 4;     // 1.875 MHz
    static constexpr int SAMPLE_RATE = YM_CLOCK / 64; // 29296.875 Hz (reported as 29297)

    struct Inputs {
        uint8_t ppi_a = 0;      // coins, gear, service (active high)
        uint8_t ppi_c = 0x80;   // sound PCB jumper
        uint8_t steer = 0;      // 4-bit wheel encoder count
        uint8_t accel = 0, brake = 0; // 0..15
        uint8_t ym1_a = 0xff, ym1_b = 0xff; // Junior: switches on YM IC19 ports
    };

    explicit BBSound(bool junior = false);
    ~BBSound();

    void attach(const std::vector<uint8_t>* program) { prog_ = program; }
    void reset();
    void run(int z80_cycles);
    void set_halt(bool h) { halted_ = h; }
    bool halted() const { return halted_; }
    Inputs in;

    // main CPU access to the sound RAM
    uint8_t ram_r(uint16_t a) const { return ram_[a & 0x7ff]; }
    void ram_w(uint16_t a, uint8_t v) { ram_[a & 0x7ff] = v; }
    // the main CPU sees the Z80's whole address space through a window
    uint8_t space_r(uint16_t a);
    void space_w(uint16_t a, uint8_t v);

    int sample_rate() const { return 29297; }
    void take_samples(std::vector<int16_t>& out);

    std::vector<uint8_t> save() const;
    bool load(const std::vector<uint8_t>& data);

private:
    struct YM;
    static uint8_t rd(void* u, uint16_t a);
    static void wr(void* u, uint16_t a, uint8_t v);
    static uint8_t port_rd(z80* z, uint8_t port);
    static void port_wr(z80* z, uint8_t port, uint8_t v);
    void hook_z80();
    void pit_w(int offset, uint8_t v);
    void sample();

    bool junior_;
    z80 z_{};
    std::unique_ptr<YM> ym_[2];
    const std::vector<uint8_t>* prog_ = nullptr;
    uint8_t ram_[0x800] = {};
    bool halted_ = false;

    // 8253 (only the count registers matter: mode 3 square waves)
    uint16_t pit_count_[3] = {};
    int pit_idx_[3] = {};
    // YM port outputs (inverted as on the board)
    uint8_t ym1_out_a_ = 0, ym2_out_a_ = 0, ym2_out_b_ = 0;
    float ym_gain_[2] = {2.0f, 2.0f};
    // engine phase accumulators (24-bit fraction), noise source
    uint32_t step0_ = 0, step1_ = 0;
    int nlfsr_a_ = 0, nlfsr_b_ = 1, nlfsr_c_ = 0, nlfsr_d_ = 0, ncount_ = 0;

    int64_t irq_acc_ = 0;       // Z80 clocks toward the next periodic interrupt
    int64_t smp_acc_ = 0;       // Z80 clocks toward the next output sample (128 per sample)
    float dc_[2] = {0, 0};      // DC blocker state
    float dc_in_[2] = {0, 0};
    int64_t budget_ = 0;        // Z80 clocks owed (negative: run ahead)
    std::vector<int16_t> out_;
};

} // namespace vp::tatsumi
