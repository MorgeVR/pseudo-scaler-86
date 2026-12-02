// Pseudo Scaler 86 - 68000 CPU (Musashi) with support for several instances.
//
// Musashi keeps one global CPU state, so each M68000 owns a saved context and
// the active one is swapped in for its time slice. Memory accesses go to the
// active CPU's Bus.
//
// Interrupts follow MAME's HOLD_LINE behaviour: a level stays asserted until
// the CPU acknowledges it.
//
// Instruction hooks call a function before the instruction at a given PC
// executes. They are how the hybrid engine observes or replaces original
// routines (e.g. capturing object depth for stereo, or running a native C++
// port of a routine instead of the 68000 code).
#pragma once
#include <cstdint>
#include <functional>
#include <unordered_map>
#include <vector>

namespace vp {

struct Bus {
    virtual ~Bus() = default;
    virtual uint8_t  read8(uint32_t addr) = 0;
    virtual uint16_t read16(uint32_t addr) = 0;
    virtual void     write8(uint32_t addr, uint8_t v) = 0;
    virtual void     write16(uint32_t addr, uint16_t v) = 0;
    // Fast path for instruction fetch; default goes through read16.
    virtual uint16_t fetch16(uint32_t addr) { return read16(addr); }
};

class M68000 {
public:
    using Hook = std::function<void(M68000&)>;

    explicit M68000(Bus& bus, const char* name);
    ~M68000();
    M68000(const M68000&) = delete;
    M68000& operator=(const M68000&) = delete;

    void reset();                 // pulse reset: fetch SSP/PC from vectors
    int  run(int cycles);         // returns cycles actually executed
    void set_irq(int level);      // HOLD_LINE: hold only this line (0 = none)
    void assert_irq(int level);   // HOLD_LINE: hold this line as well as any others
    // ASSERT_LINE / CLEAR_LINE on one level (not dropped by the acknowledge);
    // clearing also drops a held request on that level
    void set_line(int level, bool asserted);
    void set_halted(bool h) { halted_ = h; } // held in reset by external logic
    bool halted() const { return halted_; }

    uint32_t pc() const;
    uint32_t reg_d(int n) const;
    uint32_t reg_a(int n) const;
    void     set_reg_d(int n, uint32_t v);
    void     set_reg_a(int n, uint32_t v);
    void     set_pc(uint32_t v);

    // Register a hook at a PC. Hooks run before the instruction executes.
    void add_hook(uint32_t pc, Hook h);
    void end_timeslice();

    // save states: plain CPU state + interrupt/halt lines. Call between
    // time slices (no CPU active).
    std::vector<uint8_t> save() const;
    bool load(const std::vector<uint8_t>& data);

    Bus& bus() { return bus_; }
    const char* name() const { return name_; }
    uint64_t total_cycles() const { return total_cycles_; }

    // used by the Musashi callbacks
    static M68000* active();
    int  on_int_ack(int level);
    void on_instr(uint32_t pc);

private:
    void activate();
    void deactivate();

    Bus& bus_;
    const char* name_;
    std::vector<uint8_t> ctx_;
    int irq_level_ = 0;
    uint8_t irq_mask_ = 0;     // held lines
    uint8_t assert_mask_ = 0;  // asserted lines
    int irq_level_hold() const { for (int l = 7; l > 0; --l) if (irq_mask_ & (1u << l)) return l; return 0; }
    void update_irq();
    bool halted_ = false;
    uint64_t total_cycles_ = 0;
    std::unordered_map<uint32_t, std::vector<Hook>> hooks_;
    std::vector<uint8_t> hook_map_; // one bit per 2 bytes of address space covered (16 MB / 2)
};

} // namespace vp
