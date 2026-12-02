// Pseudo Scaler 86 - Intel 8086 CPU core.
//
// A straightforward interpreter written for the engine (Tatsumi TX-1 and
// Buggy Boy run two 8086s). Each instance owns its state, so any number can
// run side by side. It models what arcade boards rely on: the full 8086
// instruction set including the undocumented aliases, the INTR line with an
// acknowledge vector, NMI, the TEST pin used by WAIT, HLT, and approximate
// per-instruction clock counts. Long REP string instructions stop when the
// time slice runs out and resume where they left off, as on the real chip.
#pragma once
#include <cstdint>
#include <vector>

namespace vp {

struct Bus86 {
    virtual ~Bus86() = default;
    // 20-bit physical addresses. Word accesses at even addresses go through
    // read16/write16 (one bus cycle on the 16-bit 8086); odd ones are split.
    virtual uint8_t  read8(uint32_t a) = 0;
    virtual void     write8(uint32_t a, uint8_t v) = 0;
    virtual uint16_t read16(uint32_t a) { return uint16_t(read8(a) | (read8(a + 1) << 8)); }
    virtual void     write16(uint32_t a, uint16_t v) { write8(a, uint8_t(v)); write8(a + 1, uint8_t(v >> 8)); }
    // instruction fetch (defaults to read8)
    virtual uint8_t  fetch8(uint32_t a) { return read8(a); }
    virtual uint8_t  in8(uint16_t port) { (void)port; return 0xff; }
    virtual void     out8(uint16_t port, uint8_t v) { (void)port; (void)v; }
};

class I8086 {
public:
    enum Reg16 { AX, CX, DX, BX, SP, BP, SI, DI };
    enum Seg { ES, CS, SS, DS };
    enum Flag : uint16_t {
        CF = 0x0001, PF = 0x0004, AF = 0x0010, ZF = 0x0040, SF = 0x0080,
        TF = 0x0100, IF = 0x0200, DF = 0x0400, OF = 0x0800,
    };

    explicit I8086(Bus86& bus) : bus_(bus) { reset(); }

    void reset();
    // Run for at least 'cycles' clocks (stops early only on end_timeslice).
    // Returns clocks actually used.
    int run(int cycles);
    // Execute exactly one instruction (or interrupt entry); returns clocks.
    int step();
    void end_timeslice() { remaining_ = 0; }

    // INTR: level-triggered; 'hold' clears the line when acknowledged (MAME
    // HOLD_LINE behaviour).
    void set_irq(bool asserted, uint8_t vector, bool hold = true) { irq_ = asserted; irq_vector_ = vector; irq_hold_ = hold; }
    void nmi() { nmi_pending_ = true; }
    // TEST pin: WAIT spins while the pin is not asserted.
    void set_test(bool asserted) { test_asserted_ = asserted; }
    bool halted() const { return halted_; }

    // register access (tests, debugging)
    uint16_t r[8] = {};
    uint16_t sreg[4] = {};
    uint16_t ip = 0;
    uint16_t flags() const { return uint16_t((flags_ & 0x0fd5) | 0xf002); }
    void set_flags(uint16_t f) { flags_ = f & 0x0fd5; }
    uint64_t total_cycles() const { return total_; }

    std::vector<uint8_t> save() const;
    bool load(const std::vector<uint8_t>& d);

private:
    // memory helpers
    uint32_t phys(int seg, uint16_t off) const { return ((uint32_t(sreg[seg]) << 4) + off) & 0xfffff; }
    uint8_t  rb(int seg, uint16_t off) { return bus_.read8(phys(seg, off)); }
    uint16_t rw(int seg, uint16_t off);
    void     wb(int seg, uint16_t off, uint8_t v) { bus_.write8(phys(seg, off), v); }
    void     ww(int seg, uint16_t off, uint16_t v);
    uint8_t  fetch() { const uint8_t v = bus_.fetch8(phys(CS, ip)); ip = uint16_t(ip + 1); return v; }
    uint16_t fetchw() { const uint16_t lo = fetch(); return uint16_t(lo | (fetch() << 8)); }
    void push(uint16_t v) { r[SP] = uint16_t(r[SP] - 2); ww(SS, r[SP], v); }
    uint16_t pop() { const uint16_t v = rw(SS, r[SP]); r[SP] = uint16_t(r[SP] + 2); return v; }

    uint8_t reg8(int n) const { return n < 4 ? uint8_t(r[n]) : uint8_t(r[n - 4] >> 8); }
    void set_reg8(int n, uint8_t v)
    {
        if (n < 4) r[n] = uint16_t((r[n] & 0xff00) | v);
        else r[n - 4] = uint16_t((r[n - 4] & 0x00ff) | (v << 8));
    }

    // ModR/M
    struct ModRM { int mod, reg, rm; int seg; uint16_t off; };
    ModRM modrm_;
    void decode_modrm();
    uint8_t  rm8() { return modrm_.mod == 3 ? reg8(modrm_.rm) : rb(modrm_.seg, modrm_.off); }
    uint16_t rm16() { return modrm_.mod == 3 ? r[modrm_.rm] : rw(modrm_.seg, modrm_.off); }
    void set_rm8(uint8_t v) { if (modrm_.mod == 3) set_reg8(modrm_.rm, v); else wb(modrm_.seg, modrm_.off, v); }
    void set_rm16(uint16_t v) { if (modrm_.mod == 3) r[modrm_.rm] = v; else ww(modrm_.seg, modrm_.off, v); }
    bool mem() const { return modrm_.mod != 3; }

    // flags
    void setf(uint16_t f, bool on) { if (on) flags_ |= f; else flags_ &= uint16_t(~f); }
    bool getf(uint16_t f) const { return (flags_ & f) != 0; }
    void szp8(uint8_t v);
    void szp16(uint16_t v);
    uint32_t alu(int op, uint32_t a, uint32_t b, bool word); // op: 0 add 1 or 2 adc 3 sbb 4 and 5 sub 6 xor 7 cmp
    uint32_t inc_dec(uint32_t a, bool dec, bool word);
    uint32_t shift(int op, uint32_t v, int count, bool word);
    bool cond(int cc) const;

    void interrupt(uint8_t vec);
    int  exec(uint8_t op);
    int  string_op(uint8_t op);
    int  group3(bool word);
    void divide_error();

    Bus86& bus_;
    uint16_t flags_ = 0;
    int seg_override_ = -1;
    int rep_ = 0;           // 0 none, 0xf2 REPNZ, 0xf3 REPZ
    uint16_t insn_ip_ = 0;  // start of the current instruction including prefixes
    bool halted_ = false;
    bool irq_ = false, irq_hold_ = true;
    uint8_t irq_vector_ = 0;
    bool nmi_pending_ = false;
    bool test_asserted_ = true;
    bool inhibit_irq_ = false; // after MOV/POP SS and prefixes
    int remaining_ = 0;
    int cycles_ = 0;        // clocks used by the instruction being executed
    uint64_t total_ = 0;
};

} // namespace vp
