// Pseudo Scaler 86 - Motorola 6809 / 6809E CPU core.
//
// Written for this engine from the Motorola MC6809 programming manual:
// all documented instructions and addressing modes, CWAI / SYNC, the three
// interrupt lines and documented cycle counts. Interrupt requests use
// "hold" semantics like MAME's HOLD_LINE: a request stays pending until
// the CPU takes it (or it is cleared).
#pragma once
#include <cstdint>
#include <vector>

namespace vp {

struct Bus6809 {
    virtual ~Bus6809() = default;
    virtual uint8_t read(uint16_t a) = 0;
    virtual void write(uint16_t a, uint8_t v) = 0;
};

class M6809 {
public:
    enum : uint8_t { CC_C = 0x01, CC_V = 0x02, CC_Z = 0x04, CC_N = 0x08, CC_I = 0x10, CC_H = 0x20, CC_F = 0x40, CC_E = 0x80 };

    explicit M6809(Bus6809& bus) : bus_(bus) {}
    void reset();
    // Runs at least 'cycles' cycles; returns the cycles actually used.
    int run(int cycles);
    int step();                   // one instruction (or interrupt entry)

    void irq_hold() { irq_ = true; }
    void firq_hold() { firq_ = true; }
    void nmi() { nmi_ = true; }
    void clear_irq() { irq_ = false; }
    void clear_firq() { firq_ = false; }

    uint16_t pc() const { return r_.pc; }
    uint64_t total_cycles() const { return r_.total; }

    struct Regs {
        uint8_t a = 0, b = 0, dp = 0, cc = CC_I | CC_F;
        uint16_t x = 0, y = 0, u = 0, s = 0, pc = 0;
        uint8_t waiting = 0;     // 1: CWAI (state pushed), 2: SYNC
        uint8_t pad[3] = {};
        uint64_t total = 0;
    };
    std::vector<uint8_t> save() const;
    bool load(const std::vector<uint8_t>& v);

    // for tests
    Regs& regs() { return r_; }

private:
    uint8_t rd(uint16_t a) { return bus_.read(a); }
    void wr(uint16_t a, uint8_t v) { bus_.write(a, v); }
    uint16_t rd16(uint16_t a) { return uint16_t((rd(a) << 8) | rd(uint16_t(a + 1))); }
    void wr16(uint16_t a, uint16_t v) { wr(a, uint8_t(v >> 8)); wr(uint16_t(a + 1), uint8_t(v)); }
    uint8_t fetch() { return rd(r_.pc++); }
    uint16_t fetch16() { const uint16_t v = rd16(r_.pc); r_.pc = uint16_t(r_.pc + 2); return v; }
    uint16_t d() const { return uint16_t((r_.a << 8) | r_.b); }
    void set_d(uint16_t v) { r_.a = uint8_t(v >> 8); r_.b = uint8_t(v); }

    void push8(uint16_t& sp, uint8_t v) { wr(--sp, v); }
    void push16(uint16_t& sp, uint16_t v) { wr(--sp, uint8_t(v)); wr(--sp, uint8_t(v >> 8)); }
    uint8_t pull8(uint16_t& sp) { return rd(sp++); }
    uint16_t pull16(uint16_t& sp) { const uint8_t h = rd(sp++); return uint16_t((h << 8) | rd(sp++)); }
    int push_regs(uint16_t& sp, uint8_t mask, bool user_stack);
    int pull_regs(uint16_t& sp, uint8_t mask, bool user_stack);
    void push_all();               // entire state, E set

    uint16_t ea_direct() { return uint16_t((r_.dp << 8) | fetch()); }
    uint16_t ea_extended() { return fetch16(); }
    uint16_t ea_indexed(int& cyc);
    uint16_t& ireg(uint8_t post);

    // flags
    void nz8(uint8_t v) { r_.cc = uint8_t((r_.cc & ~(CC_N | CC_Z)) | (v & 0x80 ? CC_N : 0) | (v ? 0 : CC_Z)); }
    void nz16(uint16_t v) { r_.cc = uint8_t((r_.cc & ~(CC_N | CC_Z)) | (v & 0x8000 ? CC_N : 0) | (v ? 0 : CC_Z)); }
    uint8_t add8(uint8_t a, uint8_t b, int c);
    uint8_t sub8(uint8_t a, uint8_t b, int c);
    uint16_t add16(uint16_t a, uint16_t b);
    uint16_t sub16(uint16_t a, uint16_t b);
    uint8_t rmw(int op, uint8_t m);  // NEG COM LSR ROR ASR ASL ROL DEC INC TST CLR (low nibble of the opcode)
    bool cond(int op) const;
    uint16_t get_reg(int code) const;
    void set_reg(int code, uint16_t v);

    int interrupts();              // takes a pending interrupt; returns cycles (0: none)
    int exec_page0(uint8_t op);
    int exec_page2(uint8_t op);
    int exec_page3(uint8_t op);

    Bus6809& bus_;
    Regs r_;
    bool irq_ = false, firq_ = false, nmi_ = false;
};

} // namespace vp
