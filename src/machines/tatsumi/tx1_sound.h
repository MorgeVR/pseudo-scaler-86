// Pseudo Scaler 86 - TX-1 sound board.
//
// Z80 at 3 MHz, 2 KB RAM shared with the main CPU, an AY-3-8910 whose ports
// drive the engine gains and speaker switching, an 8253 whose three channels
// clock 4013 flip-flop chains into resistor networks (player and opponent
// engines), and an 8255 that reads the coins, gear lever and the pedal /
// wheel latches. Modelled on MAME's tx1 sound driver (audio/tx1.c).
#pragma once
#include <cstdint>
#include <memory>
#include <vector>

#include "core/state.h"

extern "C" {
#include "z80.h"
}

namespace vp::tatsumi {

class TX1Sound {
public:
    static constexpr int PIXEL_CLOCK = 6000000;
    static constexpr int Z80_CLOCK = PIXEL_CLOCK / 2;   // 3 MHz
    static constexpr int AY_CLOCK = PIXEL_CLOCK / 8;    // 750 kHz
    static constexpr int OUT_RATE = Z80_CLOCK / 64;     // 46875 Hz

    struct Inputs {
        uint8_t ppi_c = 0;     // coins, service, gear (active high)
        uint8_t ppi_d = 0x80;  // sound PCB jumper (port B high nibble)
        uint8_t steer = 0, accel = 0, brake = 0; // 4-bit counters
    };

    TX1Sound();
    ~TX1Sound();
    void attach(const std::vector<uint8_t>* program) { prog_ = program; }
    void reset();
    void run(int z80_cycles);
    void set_halt(bool h) { halted_ = h; }
    Inputs in;

    uint8_t space_r(uint16_t a);
    void space_w(uint16_t a, uint8_t v);

    int sample_rate() const { return OUT_RATE; }
    void take_samples(std::vector<int16_t>& out);
    std::vector<uint8_t> save() const;
    bool load(const std::vector<uint8_t>& data);

private:
    struct AY;
    static uint8_t rd(void* u, uint16_t a);
    static void wr(void* u, uint16_t a, uint8_t v);
    static uint8_t port_rd(z80* z, uint8_t port);
    static void port_wr(z80* z, uint8_t port, uint8_t v);
    void hook_z80();
    void pit_w(int offset, uint8_t v);
    void sample();

    z80 z_{};
    std::unique_ptr<AY> ay_;
    const std::vector<uint8_t>* prog_ = nullptr;
    uint8_t ram_[0x800] = {};
    bool halted_ = false;
    uint8_t latch_a_ = 0, latch_b_ = 0;
    uint16_t pit_count_[3] = {};
    int pit_idx_[3] = {};
    uint8_t ay_out_a_ = 0, ay_out_b_ = 0;
    float ay_gain_ = 2.0f;
    uint32_t step_[3] = {};
    int eng_[3][4] = {};
    double pit_out_[3] = {};
    int ay_div_ = 0;
    double ay_last_ = 0;
    int64_t irq_acc_ = 0, smp_acc_ = 0;
    float dc_ = 0, dc_in_ = 0;
    int64_t budget_ = 0;        // Z80 clocks owed (negative: run ahead)
    std::vector<int16_t> out_;
};

} // namespace vp::tatsumi
