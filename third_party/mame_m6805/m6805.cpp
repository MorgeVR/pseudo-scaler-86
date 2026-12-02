// license:BSD-3-Clause
// copyright-holders:Aaron Giles, Vas Crabb
/*** m6805: Portable 6805 emulator ******************************************

    m6805.c (Also supports hd68705 and hd63705 variants)

    Trimmed for Pseudo Scaler 86 to the HD63705Z0 (see m6805.h).

  K.Wilkins 18/03/99 - Added 63705 functonality and modified all CPU functions
                       necessary to support:
                           Variable width address bus
                           Different stack pointer
                           Alternate boot vectors
                           Alternate interrups vectors

*****************************************************************************/

#include <vector>
#include "m6805.h"
#include "m6805defs.h"

#include <algorithm>
#include <cstring>

#define OP(name)        (&m6805_base_device::name<big>)
#define OPN(name,n)     (&m6805_base_device::name<big, n>)
#define OP_T(name)      (&m6805_base_device::name<big, true>)
#define OP_F(name)      (&m6805_base_device::name<big, false>)
#define OP_IM(name)     (&m6805_base_device::name<big, addr_mode::IM>)
#define OP_DI(name)     (&m6805_base_device::name<big, addr_mode::DI>)
#define OP_EX(name)     (&m6805_base_device::name<big, addr_mode::EX>)
#define OP_IX(name)     (&m6805_base_device::name<big, addr_mode::IX>)
#define OP_IX1(name)    (&m6805_base_device::name<big, addr_mode::IX1>)
#define OP_IX2(name)    (&m6805_base_device::name<big, addr_mode::IX2>)

#include "6805ops.hxx"

#define big true


const m6805_base_device::op_handler_table m6805_base_device::s_hmos_b_ops =
{
	/*      0/8          1/9          2/A          3/B          4/C          5/D          6/E          7/F */
	/* 0 */ OPN(brset,0),OPN(brclr,0),OPN(brset,1),OPN(brclr,1),OPN(brset,2),OPN(brclr,2),OPN(brset,3),OPN(brclr,3),
			OPN(brset,4),OPN(brclr,4),OPN(brset,5),OPN(brclr,5),OPN(brset,6),OPN(brclr,6),OPN(brset,7),OPN(brclr,7),
	/* 1 */ OPN(bset,0), OPN(bclr,0), OPN(bset,1), OPN(bclr,1), OPN(bset,2), OPN(bclr,2), OPN(bset,3), OPN(bclr,3),
			OPN(bset,4), OPN(bclr,4), OPN(bset,5), OPN(bclr,5), OPN(bset,6), OPN(bclr,6), OPN(bset,7), OPN(bclr,7),
	/* 2 */ OP_T(bra),   OP_F(bra),   OP_T(bhi),   OP_F(bhi),   OP_T(bcc),   OP_F(bcc),   OP_T(bne),   OP_F(bne),
			OP_T(bhcc),  OP_F(bhcc),  OP_T(bpl),   OP_F(bpl),   OP_T(bmc),   OP_F(bmc),   OP_T(bil),   OP_F(bil),
	/* 3 */ OP_DI(neg),  OP(illegal), OP(illegal), OP_DI(com),  OP_DI(lsr),  OP(illegal), OP_DI(ror),  OP_DI(asr),
			OP_DI(lsl),  OP_DI(rol),  OP_DI(dec),  OP(illegal), OP_DI(inc),  OP_DI(tst),  OP(illegal), OP_DI(clr),
	/* 4 */ OP(nega),    OP(illegal), OP(illegal), OP(coma),    OP(lsra),    OP(illegal), OP(rora),    OP(asra),
			OP(lsla),    OP(rola),    OP(deca),    OP(illegal), OP(inca),    OP(tsta),    OP(illegal), OP(clra),
	/* 5 */ OP(negx),    OP(illegal), OP(illegal), OP(comx),    OP(lsrx),    OP(illegal), OP(rorx),    OP(asrx),
			OP(lslx),    OP(rolx),    OP(decx),    OP(illegal), OP(incx),    OP(tstx),    OP(illegal), OP(clrx),
	/* 6 */ OP_IX1(neg), OP(illegal), OP(illegal), OP_IX1(com), OP_IX1(lsr), OP(illegal), OP_IX1(ror), OP_IX1(asr),
			OP_IX1(lsl), OP_IX1(rol), OP_IX1(dec), OP(illegal), OP_IX1(inc), OP_IX1(tst), OP(illegal), OP_IX1(clr),
	/* 7 */ OP_IX(neg),  OP(illegal), OP(illegal), OP_IX(com),  OP_IX(lsr),  OP(illegal), OP_IX(ror),  OP_IX(asr),
			OP_IX(lsl),  OP_IX(rol),  OP_IX(dec),  OP(illegal), OP_IX(inc),  OP_IX(tst),  OP(illegal), OP_IX(clr),
	/* 8 */ OP(rti),     OP(rts),     OP(illegal), OP(swi),     OP(illegal), OP(illegal), OP(illegal), OP(illegal),
			OP(illegal), OP(illegal), OP(illegal), OP(illegal), OP(illegal), OP(illegal), OP(illegal), OP(illegal),
	/* 9 */ OP(illegal), OP(illegal), OP(illegal), OP(illegal), OP(illegal), OP(illegal), OP(illegal), OP(tax),
			OP(clc),     OP(sec),     OP(cli),     OP(sei),     OP(rsp),     OP(nop),     OP(illegal), OP(txa),
	/* A */ OP_IM(suba), OP_IM(cmpa), OP_IM(sbca), OP_IM(cpx),  OP_IM(anda), OP_IM(bita), OP_IM(lda),  OP(illegal),
			OP_IM(eora), OP_IM(adca), OP_IM(ora),  OP_IM(adda), OP(illegal), OP(bsr),     OP_IM(ldx),  OP(illegal),
	/* B */ OP_DI(suba), OP_DI(cmpa), OP_DI(sbca), OP_DI(cpx),  OP_DI(anda), OP_DI(bita), OP_DI(lda),  OP_DI(sta),
			OP_DI(eora), OP_DI(adca), OP_DI(ora),  OP_DI(adda), OP_DI(jmp),  OP_DI(jsr),  OP_DI(ldx),  OP_DI(stx),
	/* C */ OP_EX(suba), OP_EX(cmpa), OP_EX(sbca), OP_EX(cpx),  OP_EX(anda), OP_EX(bita), OP_EX(lda),  OP_EX(sta),
			OP_EX(eora), OP_EX(adca), OP_EX(ora),  OP_EX(adda), OP_EX(jmp),  OP_EX(jsr),  OP_EX(ldx),  OP_EX(stx),
	/* D */ OP_IX2(suba),OP_IX2(cmpa),OP_IX2(sbca),OP_IX2(cpx), OP_IX2(anda),OP_IX2(bita),OP_IX2(lda), OP_IX2(sta),
			OP_IX2(eora),OP_IX2(adca),OP_IX2(ora), OP_IX2(adda),OP_IX2(jmp), OP_IX2(jsr), OP_IX2(ldx), OP_IX2(stx),
	/* E */ OP_IX1(suba),OP_IX1(cmpa),OP_IX1(sbca),OP_IX1(cpx), OP_IX1(anda),OP_IX1(bita),OP_IX1(lda), OP_IX1(sta),
			OP_IX1(eora),OP_IX1(adca),OP_IX1(ora), OP_IX1(adda),OP_IX1(jmp), OP_IX1(jsr), OP_IX1(ldx), OP_IX1(stx),
	/* F */ OP_IX(suba), OP_IX(cmpa), OP_IX(sbca), OP_IX(cpx),  OP_IX(anda), OP_IX(bita), OP_IX(lda),  OP_IX(sta),
			OP_IX(eora), OP_IX(adca), OP_IX(ora),  OP_IX(adda), OP_IX(jmp),  OP_IX(jsr),  OP_IX(ldx),  OP_IX(stx)
};

#undef big

#define XX 4 // illegal opcode unknown cycle count

const m6805_base_device::cycle_count_table m6805_base_device::s_hd63705_cycles =
{
		/* 0  1  2  3  4  5  6  7  8  9  A  B  C  D  E  F */
	/*0*/  5, 5, 5, 5, 5, 5, 5, 5, 5, 5, 5, 5, 5, 5, 5, 5,
	/*1*/  5, 5, 5, 5, 5, 5, 5, 5, 5, 5, 5, 5, 5, 5, 5, 5,
	/*2*/  3, 3, 3, 3, 3, 3, 3, 3, 3, 3, 3, 3, 3, 3, 3, 3,
	/*3*/  5,XX,XX, 5, 5,XX, 5, 5, 5, 5, 5,XX, 5, 4,XX, 5,
	/*4*/  2,XX,11, 2, 2,XX, 2, 2, 2, 2, 2,XX, 2, 2,XX, 2,
	/*5*/  2,XX,XX, 2, 2,XX, 2, 2, 2, 2, 2,XX, 2, 2,XX, 2,
	/*6*/  6,XX,XX, 6, 6,XX, 6, 6, 6, 6, 6,XX, 6, 5,XX, 6,
	/*7*/  5,XX,XX, 5, 5,XX, 5, 5, 5, 5, 5,XX, 5, 4,XX, 5,
	/*8*/  9, 6,XX,11,XX,XX,XX,XX,XX,XX,XX,XX,XX, 2, 4, 4,
	/*9*/ XX,XX,XX,XX,XX,XX,XX, 2, 1, 1, 2, 2, 2, 1,XX, 2,
	/*A*/  2, 2, 2, 2, 2, 2, 2,XX, 2, 2, 2, 2,XX, 6, 2,XX,
	/*B*/  3, 3, 3, 3, 3, 3, 3, 3, 3, 3, 3, 3, 2, 6, 3, 3,
	/*C*/  4, 4, 4, 4, 4, 4, 4, 4, 4, 4, 4, 4, 3, 7, 4, 4,
	/*D*/  5, 5, 5, 5, 5, 5, 5, 5, 5, 5, 5, 5, 4, 7, 5, 5,
	/*E*/  4, 4, 4, 4, 4, 4, 4, 4, 4, 4, 4, 4, 3, 6, 4, 4,
	/*F*/  3, 3, 3, 3, 3, 3, 3, 4, 3, 3, 3, 3, 2, 6, 3, 4
};

#undef XX // /illegal opcode unknown cc



// ---------------------------------------------------------------------------
// device plumbing (from m6805.cpp / hd6305.cpp, HD63705Z0)
// ---------------------------------------------------------------------------
m6805_base_device::m6805_base_device(CompatBus& mem)
	: m_mem{mem}
	, m_params{ s_hmos_b_ops, s_hd63705_cycles, 16, 0x017f, 0x0100, 0x1fff, 0x1ffa }
{
	m_space.bus = &mem;
	reset();
}

void m6805_base_device::reset()
{
	m_ea.d = 0;
	m_pc.d = 0;
	m_s.d = 0;
	m_s.w.l = SP_MASK;
	m_a = 0;
	m_x = 0;
	m_cc = 0;
	m_pending_interrupts = 0;
	std::fill(std::begin(m_irq_state), std::end(m_irq_state), 0);
	m_nmi_state = 0;
	m_icount = 0;

	// IRQ disabled
	SEI;

	rm16<true>(0xfffe & m_params.m_vector_mask, m_pc);
}

void m6805_base_device::set_input_line(int inputnum, int state)
{
	if (inputnum == INPUT_LINE_NMI) {
		if (m_nmi_state != state) {
			m_nmi_state = state;
			if (state != CLEAR_LINE)
				m_pending_interrupts |= 1 << HD63705_INT_NMI;
		}
	}
	else if (inputnum <= HD63705_INT_ADCONV) {
		if (m_irq_state[inputnum] != state) {
			m_irq_state[inputnum] = state;
			if (state != CLEAR_LINE)
				m_pending_interrupts |= 1 << inputnum;
		}
	}
}

void m6805_base_device::interrupt_vector()
{
	// Need to add emulation of other interrupt sources here KW-2/4/99
	// This is just a quick patch for Namco System 2 operation

	if ((m_pending_interrupts & (1 << HD63705_INT_IRQ1)) != 0) {
		m_pending_interrupts &= ~(1 << HD63705_INT_IRQ1);
		rm16<true>(0x1ff8, m_pc);
	}
	else if ((m_pending_interrupts & (1 << HD63705_INT_IRQ2)) != 0) {
		m_pending_interrupts &= ~(1 << HD63705_INT_IRQ2);
		rm16<true>(0x1fec, m_pc);
	}
	else if ((m_pending_interrupts & (1 << HD63705_INT_ADCONV)) != 0) {
		m_pending_interrupts &= ~(1 << HD63705_INT_ADCONV);
		rm16<true>(0x1fea, m_pc);
	}
	else if ((m_pending_interrupts & (1 << HD63705_INT_TIMER1)) != 0) {
		m_pending_interrupts &= ~(1 << HD63705_INT_TIMER1);
		rm16<true>(0x1ff6, m_pc);
	}
	else if ((m_pending_interrupts & (1 << HD63705_INT_TIMER2)) != 0) {
		m_pending_interrupts &= ~(1 << HD63705_INT_TIMER2);
		rm16<true>(0x1ff4, m_pc);
	}
	else if ((m_pending_interrupts & (1 << HD63705_INT_TIMER3)) != 0) {
		m_pending_interrupts &= ~(1 << HD63705_INT_TIMER3);
		rm16<true>(0x1ff2, m_pc);
	}
	else if ((m_pending_interrupts & (1 << HD63705_INT_PCI)) != 0) {
		m_pending_interrupts &= ~(1 << HD63705_INT_PCI);
		rm16<true>(0x1ff0, m_pc);
	}
	else if ((m_pending_interrupts & (1 << HD63705_INT_SCI)) != 0) {
		m_pending_interrupts &= ~(1 << HD63705_INT_SCI);
		rm16<true>(0x1fee, m_pc);
	}
}

void m6805_base_device::interrupt()
{
	// the 6805 latches interrupt requests internally, so we don't clear
	// pending_interrupts until the interrupt is taken, no matter what the
	// external IRQ pin does.

	if (BIT(m_pending_interrupts, HD63705_INT_NMI)) {
		pushword<true>(m_pc);
		pushbyte<true>(m_x);
		pushbyte<true>(m_a);
		pushbyte<true>(m_cc);
		SEI;
		standard_irq_callback(0, m_pc.w.l);
		rm16<true>(0x1ffc, m_pc);
		m_pending_interrupts &= ~(1 << HD63705_INT_NMI);
		m_icount -= 11;
	}
	else if ((m_pending_interrupts & ((1 << M6805_IRQ_LINE) | HD63705_INT_MASK)) != 0) {
		if ((CC & IFLAG) == 0) {
			// standard IRQ
			pushword<true>(m_pc);
			pushbyte<true>(m_x);
			pushbyte<true>(m_a);
			pushbyte<true>(m_cc);
			SEI;
			standard_irq_callback(0, m_pc.w.l);
			interrupt_vector();
			m_pending_interrupts &= ~(1 << M6805_IRQ_LINE);
			m_icount -= 11;
		}
	}
}

int m6805_base_device::run(int cycles)
{
	m_icount += cycles;
	const int start = m_icount;
	S = SP_ADJUST( S ); // Taken from CPU_SET_CONTEXT when pointer'ifying
	int used = 0;
	while (m_icount > 0)
	{
		const int before = m_icount;
		if (m_pending_interrupts != 0)
			interrupt();

		u8 const ireg = rdop<true>(PC++);

		(this->*m_params.m_ops[ireg])();
		m_icount -= m_params.m_cycles[ireg];
		used += before - m_icount;
	}
	(void)start;
	return used;
}

std::vector<u8> m6805_base_device::save() const
{
	State st{};
	st.ea = m_ea.d; st.pc = m_pc.d; st.s = m_s.d;
	st.a = m_a; st.x = m_x; st.cc = m_cc;
	st.pending = m_pending_interrupts;
	std::memcpy(st.irq_state, m_irq_state, sizeof st.irq_state);
	st.nmi_state = m_nmi_state;
	std::vector<u8> v(sizeof st + sizeof m_icount);
	std::memcpy(v.data(), &st, sizeof st);
	std::memcpy(v.data() + sizeof st, &m_icount, sizeof m_icount);
	return v;
}

bool m6805_base_device::load(const std::vector<u8>& v)
{
	State st{};
	if (v.size() != sizeof st + sizeof m_icount) return false;
	std::memcpy(&st, v.data(), sizeof st);
	std::memcpy(&m_icount, v.data() + sizeof st, sizeof m_icount);
	m_ea.d = st.ea; m_pc.d = st.pc; m_s.d = st.s;
	m_a = st.a; m_x = st.x; m_cc = st.cc;
	m_pending_interrupts = st.pending;
	std::memcpy(m_irq_state, st.irq_state, sizeof st.irq_state);
	m_nmi_state = st.nmi_state;
	return true;
}
