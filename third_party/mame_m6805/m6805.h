// license:BSD-3-Clause
// copyright-holders:Aaron Giles, Vas Crabb
//
// MAME's m6805 core (m6805.cpp / 6805ops.hxx / hd6305.cpp), trimmed for
// Pseudo Scaler 86 to the one variant it needs: the Hitachi HD63705Z0 used
// as the Namco C65 I/O MCU (16-bit address bus, HMOS opcode table with
// HD63705 cycle counts, its interrupt vectors). The opcode handlers are
// MAME's, unchanged; the device plumbing is replaced by a CompatBus.
#pragma once
#include <cstdint>
#include <vector>

#include "mame_compat.h"

#ifndef MAME_COMPAT_PAIR
#define MAME_COMPAT_PAIR
union PAIR {
    struct { u8 l, h, h2, h3; } b;
    struct { u16 l, h; } w;
    u32 d;
};
#endif

// HD63705 interrupt lines (hd6305.h)
#define HD63705_INT_MASK            0x1ff
#define HD63705_INT_IRQ1            0x00
#define HD63705_INT_IRQ2            0x01
#define HD63705_INT_TIMER1          0x02
#define HD63705_INT_TIMER2          0x03
#define HD63705_INT_TIMER3          0x04
#define HD63705_INT_PCI             0x05
#define HD63705_INT_SCI             0x06
#define HD63705_INT_ADCONV          0x07
#define HD63705_INT_NMI             0x08
#define M6805_IRQ_LINE              0

class m6805_base_device
{
public:
    explicit m6805_base_device(CompatBus& mem);

    void reset();
    // runs at least 'cycles' instruction cycles (clock / 4); returns cycles used
    int run(int cycles);
    // inputnum: HD63705_INT_*, or INPUT_LINE_NMI
    void set_input_line(int inputnum, int state);
    // HOLD_LINE helper: latch an edge on the line (the 6805 latches requests)
    void pulse_input_line(int inputnum) { set_input_line(inputnum, ASSERT_LINE); set_input_line(inputnum, CLEAR_LINE); }

    u16 pc() const { return m_pc.w.l; }

    struct State {
        u32 ea, pc, s;
        u8 a, x, cc, pad;
        u16 pending;
        int irq_state[9];
        int nmi_state;
    };
    std::vector<u8> save() const;
    bool load(const std::vector<u8>& v);

protected:
    // addressing mode selector for opcode handler templates
    enum class addr_mode { IM, DI, EX, IX, IX1, IX2 };

    // CC masks      H INZC
    //            7654 3210
    enum
    {
        CFLAG = 0x01,
        ZFLAG = 0x02,
        NFLAG = 0x04,
        IFLAG = 0x08,
        HFLAG = 0x10
    };

    typedef void (m6805_base_device::*op_handler_func)();
    typedef op_handler_func const op_handler_table[256];
    typedef u8 const cycle_count_table[256];

    struct configuration_params
    {
        op_handler_table &m_ops;
        cycle_count_table &m_cycles;
        u32 m_addr_width;
        u32 m_sp_mask;
        u32 m_sp_floor;
        u16 m_vector_mask;
        u16 m_swi_vector;
    };

    static op_handler_table s_hmos_b_ops;
    static cycle_count_table s_hd63705_cycles;

    void burn_cycles(unsigned) { }

    void clr_nz()   { m_cc &= ~(NFLAG | ZFLAG); }
    void clr_nzc()  { m_cc &= ~(NFLAG | ZFLAG | CFLAG); }
    void clr_hc()   { m_cc &= ~(HFLAG | CFLAG); }
    void clr_hnzc() { m_cc &= ~(HFLAG | NFLAG | ZFLAG | CFLAG); }

    // macros for CC -- CC bits affected should be reset before calling
    void set_z8(u8 a)                       { if (!a) m_cc |= ZFLAG; }
    void set_n8(u8 a)                       { m_cc |= (a & 0x80) >> 5; }
    void set_h(u8 a, u8 b, u8 r)            { m_cc |= (a ^ b ^ r) & 0x10; }
    void set_c8(u16 a)                      { m_cc |= BIT(a, 8); }

    // combos
    void set_nz8(u8 a)                      { set_n8(a); set_z8(a); }
    void set_nzc8(u16 a)                    { set_nz8(a); set_c8(a); }
    void set_hnzc8(u8 a, u8 b, u16 r)       { set_h(a, b, r); set_nzc8(r); }

    template <bool big> unsigned    rdmem(u32 addr)             { return m_mem.read_byte(addr & 0xffff); }
    template <bool big> void        wrmem(u32 addr, u8 value)   { m_mem.write_byte(addr & 0xffff, value); }
    template <bool big> unsigned    rdop(u32 addr)              { return m_mem.read_byte(addr & 0xffff); }
    template <bool big> unsigned    rdop_arg(u32 addr)          { return m_mem.read_byte(addr & 0xffff); }

    template <bool big> unsigned    rm(u32 addr)                { return rdmem<big>(addr); }
    template <bool big> void        rm16(u32 addr, PAIR &p);
    template <bool big> void        wm(u32 addr, u8 value)      { wrmem<big>(addr, value); }

    template <bool big> void        pushbyte(u8 b);
    template <bool big> void        pushword(PAIR const &p);
    template <bool big> void        pullbyte(u8 &b);
    template <bool big> void        pullword(PAIR &p);

    template <bool big, typename T> void immbyte(T &b);
    template <bool big> void immword(PAIR &w);
    template <bool big> void skipbyte();

    template <bool big, unsigned B> void brset();
    template <bool big, unsigned B> void brclr();
    template <bool big, unsigned B> void bset();
    template <bool big, unsigned B> void bclr();

    template <bool big, bool C> void bra();
    template <bool big, bool C> void bhi();
    template <bool big, bool C> void bcc();
    template <bool big, bool C> void bne();
    template <bool big, bool C> void bhcc();
    template <bool big, bool C> void bpl();
    template <bool big, bool C> void bmc();
    template <bool big, bool C> void bil();
    template <bool big> void bsr();

    template <bool big, addr_mode M> void neg();
    template <bool big, addr_mode M> void com();
    template <bool big, addr_mode M> void lsr();
    template <bool big, addr_mode M> void ror();
    template <bool big, addr_mode M> void asr();
    template <bool big, addr_mode M> void lsl();
    template <bool big, addr_mode M> void rol();
    template <bool big, addr_mode M> void dec();
    template <bool big, addr_mode M> void inc();
    template <bool big, addr_mode M> void tst();
    template <bool big, addr_mode M> void clr();

    template <bool big> void nega();
    template <bool big> void mul();
    template <bool big> void coma();
    template <bool big> void lsra();
    template <bool big> void rora();
    template <bool big> void asra();
    template <bool big> void lsla();
    template <bool big> void rola();
    template <bool big> void deca();
    template <bool big> void inca();
    template <bool big> void tsta();
    template <bool big> void clra();

    template <bool big> void negx();
    template <bool big> void comx();
    template <bool big> void lsrx();
    template <bool big> void rorx();
    template <bool big> void asrx();
    template <bool big> void lslx();
    template <bool big> void rolx();
    template <bool big> void decx();
    template <bool big> void incx();
    template <bool big> void tstx();
    template <bool big> void clrx();

    template <bool big> void rti();
    template <bool big> void rts();
    template <bool big> void swi();
    template <bool big> void stop();
    template <bool big> void wait();

    template <bool big> void tax();
    template <bool big> void txa();

    template <bool big> void clc();
    template <bool big> void sec();
    template <bool big> void cli();
    template <bool big> void sei();

    template <bool big> void rsp();
    template <bool big> void nop();

    template <bool big, addr_mode M> void suba();
    template <bool big, addr_mode M> void cmpa();
    template <bool big, addr_mode M> void sbca();
    template <bool big, addr_mode M> void cpx();
    template <bool big, addr_mode M> void anda();
    template <bool big, addr_mode M> void bita();
    template <bool big, addr_mode M> void lda();
    template <bool big, addr_mode M> void sta();
    template <bool big, addr_mode M> void eora();
    template <bool big, addr_mode M> void adca();
    template <bool big, addr_mode M> void ora();
    template <bool big, addr_mode M> void adda();
    template <bool big, addr_mode M> void jmp();
    template <bool big, addr_mode M> void jsr();
    template <bool big, addr_mode M> void ldx();
    template <bool big, addr_mode M> void stx();

    template <bool big> void illegal();

    void interrupt();
    void interrupt_vector();
    bool test_il() { return CLEAR_LINE != m_irq_state[M6805_IRQ_LINE]; }
    void standard_irq_callback(int, u16) { }

    CompatSpace m_space;
    struct MemRef { CompatBus& bus; u8 read_byte(u32 a) { return bus.read_byte(a); } void write_byte(u32 a, u8 v) { bus.write_byte(a, v); } } m_mem;
    configuration_params const m_params;

    // CPU registers
    PAIR    m_ea;           // effective address (should really be a temporary in opcode handlers)

    PAIR    m_pc;           // Program counter
    PAIR    m_s;            // Stack pointer
    u8      m_a;            // Accumulator
    u8      m_x;            // Index register
    u8      m_cc;           // Condition codes

    uint16_t  m_pending_interrupts; /* MB */

    int     m_irq_state[9]; /* KW Additional lines for HD63705 */
    int     m_nmi_state;

    // other internal states
    int     m_icount;
};
