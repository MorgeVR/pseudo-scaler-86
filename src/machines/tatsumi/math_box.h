// Pseudo Scaler 86 - Tatsumi TX-1 / Buggy Boy arithmetic unit.
//
// The math 8086 offloads multiplies and divides to an SN74S516 16x16
// multiplier/divider, fed by a small microcode sequencer: a 512-word PROM
// whose words select an SN74S516 instruction, a data source (data ROM,
// the parallel-to-serial shifter, the CPU bus) and nibble rotations. The
// CPU kicks the sequencer through reads and writes in its 3000-3fff window
// and through reads of RAM and ROM in the "SPCS" windows.
//
// Behaviour follows the description of the hardware in MAME's tx1 driver
// (machine/tx1.c), including its state transition model of the SN74S516.
#pragma once
#include <cstdint>
#include <vector>

#include "core/state.h"

namespace vp::tatsumi {

// SN74S516 16x16 multiplier / divider
struct SN74S516 {
    int16_t  X = 0, Y = 0;
    int16_t  Z = 0;     // high word of the accumulator
    uint16_t W = 0;     // low word
    int code = 0;       // instruction sequence since the last operation
    int state = 0;
    int zwfl = 0;       // which half the next read returns

    int32_t zw() const { return int32_t((uint32_t(uint16_t(Z)) << 16) | W); }
    void set_zw(int32_t v) { Z = int16_t(uint32_t(v) >> 16); W = uint16_t(v); }
    void kick(uint16_t& data, int ins);

private:
    void update(int ins);
    void multiply();
    void divide();
};

// Buggy Boy (and Buggy Boy Junior) flavour of the sequencer.
class BuggyBoyMath {
public:
    // au_data: 0x10000-byte little-endian region (data ROM at 0, sequencer
    // PROM at 0x8000); math_rom: the math CPU's 1 MB address space image;
    // math_ram: the 2 KB math RAM as 0x400 words.
    void attach(const std::vector<uint8_t>* au_data, const std::vector<uint8_t>* math_rom, uint16_t* math_ram)
    {
        orig_ = au_data; au_ = *au_data; rom_ = math_rom; ram_ = math_ram; // a private copy: results can land on the data ROM bus
    }
    void reset();

    // offsets are byte offsets inside each window
    uint16_t math_r(uint32_t offset);
    void     math_w(uint32_t offset, uint16_t data);
    uint16_t spcs_rom_r(uint32_t offset);  // 5000-7fff
    uint16_t spcs_ram_r(uint32_t offset);  // 0800-0fff (aliases math RAM)

    void save(StateWriter& w) const;
    void load(StateReader& r);

private:
    uint16_t au_word(uint32_t i) const { return uint16_t(au_[i * 2] | (au_[i * 2 + 1] << 8)); }
    uint16_t prom(uint32_t i) const { return au_word(0x4000 + (i & 0x1ff)); }
    uint16_t datarom_addr() const;
    void update_state();
    void latch_input(uint16_t value);  // shared by the SPCS ROM / RAM windows
    void ps_shift(uint16_t value);
    int ins_with_i0() const;
    void inc_prom() { promaddr = uint16_t((promaddr + 1) & 0x1ff); }

    const std::vector<uint8_t>* orig_ = nullptr;
    std::vector<uint8_t> au_;
    const std::vector<uint8_t>* rom_ = nullptr;
    uint16_t* ram_ = nullptr;

    SN74S516 sn;
    uint16_t cpulatch = 0, promaddr = 0, inslatch = 0;
    uint32_t mux = 0;
    uint16_t ppshift = 0;
    uint32_t i0ff = 0;
    uint16_t retval = 0;
};

// TX-1 flavour: an extra mux latch with nibble-rotating outputs instead of
// the shifter rotations, and plain (not rotating) parallel-serial shifts.
class TX1Math {
public:
    void attach(const std::vector<uint8_t>* au_data, const std::vector<uint8_t>* math_rom, uint16_t* math_ram)
    {
        au_ = au_data; rom_ = math_rom; ram_ = math_ram;
    }
    void reset();
    uint16_t math_r(uint32_t offset);
    void     math_w(uint32_t offset, uint16_t data);
    uint16_t spcs_rom_r(uint32_t offset);
    uint16_t spcs_ram_r(uint32_t offset);
    void save(StateWriter& w) const;
    void load(StateReader& r);

private:
    uint16_t au_word(uint32_t i) const { return uint16_t((*au_)[i * 2] | ((*au_)[i * 2 + 1] << 8)); }
    uint16_t prom(uint32_t i) const { return au_word(0x4000 + (i & 0x1ff)); }
    uint16_t datarom_addr() const;
    int o4() const;
    uint16_t mux_out(int dsel) const;
    void update_state();
    void latch_input(uint16_t value);
    void ps_shift(uint16_t value);
    int ins_with_i0() const;
    void inc_prom() { promaddr = uint16_t((promaddr + 1) & 0x1ff); }

    const std::vector<uint8_t>* au_ = nullptr;
    const std::vector<uint8_t>* rom_ = nullptr;
    uint16_t* ram_ = nullptr;
    SN74S516 sn;
    uint16_t cpulatch = 0, promaddr = 0, inslatch = 0;
    uint32_t mux = 0;
    uint16_t ppshift = 0;
    uint32_t i0ff = 0;
    uint16_t retval = 0, muxlatch = 0;
};

} // namespace vp::tatsumi
