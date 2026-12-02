#include <vector>
#include <cstdint>
#include <utility>
#include "core/m68000.h"

extern "C" {
#include "m68k.h"
unsigned int vp_m68k_state_prefix_size(void);
}

#include <cstring>

namespace vp {

static M68000* g_active = nullptr;
static bool g_musashi_ready = false;

M68000* M68000::active() { return g_active; }

M68000::M68000(Bus& bus, const char* name) : bus_(bus), name_(name)
{
    if (!g_musashi_ready) {
        m68k_init();
        g_musashi_ready = true;
    }
    ctx_.resize(m68k_context_size());
    hook_map_.assign((1u << 24) / 2 / 8, 0);
    M68000* prev = g_active;
    if (prev) prev->deactivate();
    g_active = this;
    m68k_set_cpu_type(M68K_CPU_TYPE_68000);
    m68k_get_context(ctx_.data());
    g_active = nullptr;
    if (prev) prev->activate();
}

M68000::~M68000()
{
    if (g_active == this) g_active = nullptr;
}

void M68000::activate()
{
    m68k_set_context(ctx_.data());
    g_active = this;
    m68k_set_irq(static_cast<unsigned>(irq_level_));
}

void M68000::deactivate()
{
    m68k_get_context(ctx_.data());
    g_active = nullptr;
}

void M68000::reset()
{
    M68000* prev = g_active;
    if (prev && prev != this) prev->deactivate();
    activate();
    irq_level_ = 0;
    irq_mask_ = 0;
    assert_mask_ = 0;
    m68k_set_irq(0);
    m68k_pulse_reset();
    deactivate();
    if (prev && prev != this) prev->activate();
}

int M68000::run(int cycles)
{
    if (halted_ || cycles <= 0) return cycles > 0 ? cycles : 0;
    activate();
    int done = m68k_execute(cycles);
    deactivate();
    total_cycles_ += uint64_t(done);
    return done;
}

void M68000::update_irq()
{
    int lvl = 0;
    const unsigned m = unsigned(irq_mask_ | assert_mask_);
    for (int l = 7; l > 0; --l) if (m & (1u << l)) { lvl = l; break; }
    irq_level_ = lvl;
    if (g_active == this) m68k_set_irq(static_cast<unsigned>(lvl));
}

void M68000::set_irq(int level)
{
    irq_mask_ = level > 0 ? uint8_t(1u << (level & 7)) : 0;
    update_irq();
}

void M68000::assert_irq(int level)
{
    if (level > 0) irq_mask_ |= uint8_t(1u << (level & 7));
    update_irq();
}

void M68000::set_line(int level, bool asserted)
{
    if (level <= 0) return;
    const uint8_t b = uint8_t(1u << (level & 7));
    if (asserted) assert_mask_ |= b;
    else { assert_mask_ &= uint8_t(~b); irq_mask_ &= uint8_t(~b); }
    update_irq();
}

int M68000::on_int_ack(int level)
{
    // HOLD_LINE: the line drops once the CPU takes the interrupt; other
    // held lines stay asserted
    irq_mask_ &= uint8_t(~(1u << (level & 7)));
    update_irq();
    return M68K_INT_ACK_AUTOVECTOR;
}

std::vector<uint8_t> M68000::save() const
{
    const size_t n = vp_m68k_state_prefix_size();
    std::vector<uint8_t> v(ctx_.begin(), ctx_.begin() + long(n));
    const auto put = [&](const void* p, size_t k) { v.insert(v.end(), (const uint8_t*)p, (const uint8_t*)p + k); };
    // one held line: its level (format of earlier versions); several: 0x100 | mask
    int irq = (irq_mask_ & (irq_mask_ - 1)) ? (0x100 | irq_mask_) : (irq_mask_ ? irq_level_hold() : 0);
    irq |= int(assert_mask_) << 16;
    put(&irq, sizeof irq);
    put(&halted_, sizeof halted_);
    return v;
}

bool M68000::load(const std::vector<uint8_t>& v)
{
    const size_t n = vp_m68k_state_prefix_size();
    if (v.size() != n + sizeof irq_level_ + sizeof halted_ || g_active == this) return false;
    std::memcpy(ctx_.data(), v.data(), n); // pointer fields after the prefix stay live
    int irq = 0;
    std::memcpy(&irq, v.data() + n, sizeof irq);
    std::memcpy(&halted_, v.data() + n + sizeof irq_level_, sizeof halted_);
    assert_mask_ = uint8_t(irq >> 16);
    irq &= 0xffff;
    irq_mask_ = irq >= 0x100 ? uint8_t(irq & 0xff) : (irq > 0 ? uint8_t(1u << (irq & 7)) : 0);
    update_irq();
    return true;
}

void M68000::add_hook(uint32_t pc, Hook h)
{
    pc &= 0xffffff;
    hooks_[pc].push_back(std::move(h));
    const uint32_t b = pc >> 1;
    hook_map_[b >> 3] |= uint8_t(1u << (b & 7));
}

void M68000::on_instr(uint32_t pc)
{
    pc &= 0xffffff;
    const uint32_t b = pc >> 1;
    if (!(hook_map_[b >> 3] & (1u << (b & 7)))) return;
    auto it = hooks_.find(pc);
    if (it == hooks_.end()) return;
    for (auto& h : it->second) h(*this);
}

void M68000::end_timeslice() { if (g_active == this) m68k_end_timeslice(); }

static unsigned regget(const M68000* cpu, const std::vector<uint8_t>& ctx, m68k_register_t r)
{
    if (g_active == cpu) return m68k_get_reg(nullptr, r);
    return m68k_get_reg(const_cast<uint8_t*>(ctx.data()), r);
}

uint32_t M68000::pc() const { return regget(this, ctx_, M68K_REG_PC); }
uint32_t M68000::reg_d(int n) const { return regget(this, ctx_, m68k_register_t(M68K_REG_D0 + n)); }
uint32_t M68000::reg_a(int n) const { return regget(this, ctx_, m68k_register_t(M68K_REG_A0 + n)); }

// Register writes are only meaningful for the running CPU (from hooks).
void M68000::set_reg_d(int n, uint32_t v) { if (g_active == this) m68k_set_reg(m68k_register_t(M68K_REG_D0 + n), v); }
void M68000::set_reg_a(int n, uint32_t v) { if (g_active == this) m68k_set_reg(m68k_register_t(M68K_REG_A0 + n), v); }
void M68000::set_pc(uint32_t v) { if (g_active == this) m68k_set_reg(M68K_REG_PC, v); }

} // namespace vp

// ---------------------------------------------------------------------------
// Musashi callbacks
// ---------------------------------------------------------------------------
using vp::g_active;

extern "C" {

unsigned int m68k_read_memory_8(unsigned int a)  { return g_active->bus().read8(a & 0xffffff); }
unsigned int m68k_read_memory_16(unsigned int a) { return g_active->bus().read16(a & 0xfffffe); }
unsigned int m68k_read_memory_32(unsigned int a)
{
    auto& b = g_active->bus();
    a &= 0xfffffe;
    return (unsigned(b.read16(a)) << 16) | b.read16((a + 2) & 0xffffff);
}
unsigned int m68k_read_immediate_16(unsigned int a) { return g_active->bus().fetch16(a & 0xfffffe); }
unsigned int m68k_read_immediate_32(unsigned int a)
{
    auto& b = g_active->bus();
    a &= 0xfffffe;
    return (unsigned(b.fetch16(a)) << 16) | b.fetch16((a + 2) & 0xffffff);
}
unsigned int m68k_read_pcrelative_8(unsigned int a)  { return m68k_read_memory_8(a); }
unsigned int m68k_read_pcrelative_16(unsigned int a) { return m68k_read_memory_16(a); }
unsigned int m68k_read_pcrelative_32(unsigned int a) { return m68k_read_memory_32(a); }
unsigned int m68k_read_disassembler_8(unsigned int a)  { return m68k_read_memory_8(a); }
unsigned int m68k_read_disassembler_16(unsigned int a) { return m68k_read_memory_16(a); }
unsigned int m68k_read_disassembler_32(unsigned int a) { return m68k_read_memory_32(a); }

void m68k_write_memory_8(unsigned int a, unsigned int v)  { g_active->bus().write8(a & 0xffffff, uint8_t(v)); }
void m68k_write_memory_16(unsigned int a, unsigned int v) { g_active->bus().write16(a & 0xfffffe, uint16_t(v)); }
void m68k_write_memory_32(unsigned int a, unsigned int v)
{
    auto& b = g_active->bus();
    a &= 0xfffffe;
    b.write16(a, uint16_t(v >> 16));
    b.write16((a + 2) & 0xffffff, uint16_t(v));
}
void m68k_write_memory_32_pd(unsigned int a, unsigned int v)
{
    auto& b = g_active->bus();
    a &= 0xfffffe;
    b.write16((a + 2) & 0xffffff, uint16_t(v));
    b.write16(a, uint16_t(v >> 16));
}

int  vp_m68k_int_ack(int level) { return g_active->on_int_ack(level); }
void vp_m68k_instr_hook(unsigned int pc) { g_active->on_instr(pc); }

} // extern "C"
