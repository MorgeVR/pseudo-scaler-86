// Pseudo Scaler 86 - Namco System 2 sound board: 6809E + YM2151 + C140,
// after MAME's namcos2 driver and c140 device (R. Belmont et al., BSD-3).
//
// 6809 map: 0000-3fff banked ROM, 4000-4001 YM2151, 5000-6fff C140 (mirrored),
// 7000-7fff dual-port RAM shared with the 68000s and the I/O MCU, 8000-9fff
// RAM, c000-ffff ROM (writes to c000 select the bank). IRQ at 120 Hz; the
// C140's timer drives FIRQ. The master CPU's C148 holds the board in reset.
#pragma once
#include <cstdint>
#include <memory>
#include <vector>

#include "core/m6809.h"
#include "core/state.h"

namespace vp::namco {

// Namco C140: 24 voices of 12-bit linear or 8-bit companded PCM
class C140 {
public:
    static constexpr int VOICES = 24;
    void attach(const std::vector<uint8_t>* rom) { rom_ = rom; }
    void reset();
    uint8_t read(int off) const;
    // returns true when the INT1 line changes (see int1())
    void write(int off, uint8_t v);
    void sample(int& l, int& r);   // one sample at the chip's rate (clock)
    // INT1 timer, advanced in chip ticks
    void tick_timer(int ticks);
    bool int1() const { return int1_; }

    void save(StateWriter& w) const;
    void load(StateReader& r);

private:
    struct Voice {
        int32_t ptoffset = 0, pos = 0, key = 0, lastdt = 0, prevdt = 0, dltdt = 0;
        int32_t bank = 0, mode = 0, start = 0, end = 0, loop = 0;
    };
    uint16_t rom_word(uint32_t w) const;
    const std::vector<uint8_t>* rom_ = nullptr;
    uint8_t reg_[0x200] = {};
    Voice v_[VOICES];
    int16_t pcmtbl_[256] = {};
    bool tbl_ = false;
    bool int1_ = false;
    int32_t timer_left_ = -1;   // chip ticks until INT1 asserts (-1: stopped)
};

class Namcos2Sound : public Bus6809 {
public:
    static constexpr int CPU_CLOCK = 2048000;        // 49.152 MHz / 24
    static constexpr int YM_CLOCK = 3579545;
    static constexpr int RATE = YM_CLOCK / 64;       // output rate (YM2151 native)

    Namcos2Sound();
    ~Namcos2Sound() override;
    void attach(const std::vector<uint8_t>* program, const std::vector<uint8_t>* voices, uint8_t* dpram);
    void reset();
    void run(int cpu_cycles);
    void set_reset_line(bool asserted);
    bool in_reset() const { return in_reset_; }
    void take_samples(std::vector<int16_t>& out);

    std::vector<uint8_t> save() const;
    bool load(const std::vector<uint8_t>& data);

    uint8_t read(uint16_t a) override;
    void write(uint16_t a, uint8_t v) override;

private:
    struct YM;
    void advance(int cpu_cycles);

    M6809 cpu_{*this};
    std::unique_ptr<YM> ym_;
    C140 c140_;
    const std::vector<uint8_t>* prog_ = nullptr;
    uint8_t* dpram_ = nullptr;
    uint8_t ram_[0x2000] = {};
    int bank_ = 0;
    bool in_reset_ = true;
    int budget_ = 0;
    int irq_acc_ = 0;            // towards the 120 Hz IRQ
    int c140_acc_ = 0;           // 96 CPU cycles per C140 sample
    int64_t ym_acc_ = 0;         // YM2151 sample timing
    int c140_l_ = 0, c140_r_ = 0, c140_pl_ = 0, c140_pr_ = 0;
    std::vector<int16_t> out_;
};

} // namespace vp::namco
