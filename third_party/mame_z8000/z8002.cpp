// Zilog Z8002: MAME z8000 core (BSD-3-Clause, Juergen Buchmueller, Ernesto
// Corvi), Z8002 parts, on mame_compat.h.
#include <cstring>
#include <vector>
#include <cstdint>
#include "z8002.h"
#include "z8000cpu.h"

bool z8002_device::get_segmented_mode() const
{
	return false;
}

uint32_t z8002_device::addr_add(uint32_t addr, uint32_t addend)
{
	return (addr & 0xffff0000) | ((addr + addend) & 0xffff);
}

uint32_t z8002_device::addr_sub(uint32_t addr, uint32_t subtrahend)
{
	return (addr & 0xffff0000) | ((addr - subtrahend) & 0xffff);
}

uint16_t z8002_device::RDOP()
{
	uint16_t res = m_opcache.read_word(m_pc);
	m_pc += 2;
	return res;
}

uint32_t z8002_device::get_operand(int opnum)
{
	int i;

	for (i = 0; i < opnum; i++)
	{
		assert (m_op_valid & (1 << i));
	}

	if (! (m_op_valid & (1 << opnum)))
	{
		m_op[opnum] = m_cache.read_word(m_pc);
		m_pc += 2;
		m_op_valid |= (1 << opnum);
	}
	return m_op[opnum];
}

uint32_t z8002_device::get_addr_operand(int opnum)
{
	int i;

	for (i = 0; i < opnum; i++)
	{
		assert (m_op_valid & (1 << i));
	}

	if (! (m_op_valid & (1 << opnum)))
	{
		uint32_t seg = m_cache.read_word(m_pc);
		m_pc += 2;
		if (get_segmented_mode())
		{
			m_addr_b15 = (seg >> 15) & 1;
			if (seg & 0x8000)
			{
				m_op[opnum] = ((seg & 0x7f00) << 8) | m_cache.read_word(m_pc);
				m_pc += 2;
			}
			else
				m_op[opnum] = ((seg & 0x7f00) << 8) | (seg & 0xff);
		}
		else
			m_op[opnum] = seg;
		m_op_valid |= (1 << opnum);
	}
	return m_op[opnum];
}

uint32_t z8002_device::get_raw_addr_operand(int opnum)
{
	int i;

	for (i = 0; i < opnum; i++)
	{
		assert (m_op_valid & (1 << i));
	}

	if (! (m_op_valid & (1 << opnum)))
	{
		uint32_t seg = m_cache.read_word(m_pc);
		m_pc += 2;
		if (get_segmented_mode())
		{
			if (seg & 0x8000)
			{
				m_op[opnum] = (seg << 16) | m_cache.read_word(m_pc);
				m_pc += 2;
			}
			else
				m_op[opnum] = (seg << 16) | (seg & 0xff);
		}
		else
			m_op[opnum] = seg;
		m_op_valid |= (1 << opnum);
	}
	return m_op[opnum];
}

uint32_t z8002_device::adjust_addr_for_nonseg_mode(uint32_t addr)
{
	return addr;
}

uint8_t z8002_device::RDMEM_B(memory_access<23, 1, 0, ENDIANNESS_BIG>::specific &space, uint32_t addr)
{
	addr = adjust_addr_for_nonseg_mode(addr);
	return space.read_byte(addr);
}

uint16_t z8002_device::RDMEM_W(memory_access<23, 1, 0, ENDIANNESS_BIG>::specific &space, uint32_t addr)
{
	addr = adjust_addr_for_nonseg_mode(addr);
	addr &= ~1;
	return space.read_word(addr);
}

uint32_t z8002_device::RDMEM_L(memory_access<23, 1, 0, ENDIANNESS_BIG>::specific &space, uint32_t addr)
{
	uint32_t result;
	addr = adjust_addr_for_nonseg_mode(addr);
	addr &= ~1;
	result = space.read_word(addr) << 16;
	return result + space.read_word(addr_add(addr, 2));
}

void z8002_device::WRMEM_B(memory_access<23, 1, 0, ENDIANNESS_BIG>::specific &space, uint32_t addr, uint8_t value)
{
	addr = adjust_addr_for_nonseg_mode(addr);
	uint16_t value16 = value | (value << 8);
	space.write_word(addr & ~1, value16, BIT(addr, 0) ? 0x00ff : 0xff00);
}

void z8002_device::WRMEM_W(memory_access<23, 1, 0, ENDIANNESS_BIG>::specific  &space, uint32_t addr, uint16_t value)
{
	addr = adjust_addr_for_nonseg_mode(addr);
	addr &= ~1;
	space.write_word(addr, value);
}

void z8002_device::WRMEM_L(memory_access<23, 1, 0, ENDIANNESS_BIG>::specific &space, uint32_t addr, uint32_t value)
{
	addr = adjust_addr_for_nonseg_mode(addr);
	addr &= ~1;
	space.write_word(addr, value >> 16);
	space.write_word(addr_add(addr, 2), value & 0xffff);
}

uint8_t z8002_device::RDPORT_B(int mode, uint16_t addr)
{
	memory_access<16, 1, 0, ENDIANNESS_BIG>::specific &space = (mode == 0) ? m_io : m_sio;
	return space.read_byte(addr);
}

uint16_t z8002_device::RDPORT_W(int mode, uint16_t addr)
{
	memory_access<16, 1, 0, ENDIANNESS_BIG>::specific &space = (mode == 0) ? m_io : m_sio;
	if (BIT(addr, 0))
		return swapendian_int16(space.read_word(addr & ~1, 0xffff));
	else
		return space.read_word(addr);
}

void z8002_device::WRPORT_B(int mode, uint16_t addr, uint8_t value)
{
	memory_access<16, 1, 0, ENDIANNESS_BIG>::specific &space = (mode == 0) ? m_io : m_sio;
	uint16_t value16 = value | (value << 8);
	space.write_word(addr & ~1, value16, BIT(addr, 0) ? 0x00ff : 0xff00);
}

void z8002_device::WRPORT_W(int mode, uint16_t addr, uint16_t value)
{
	memory_access<16, 1, 0, ENDIANNESS_BIG>::specific &space = (mode == 0) ? m_io : m_sio;
	if (BIT(addr, 0))
		space.write_word(addr & ~1, swapendian_int16(value), 0xffff);
	else
		space.write_word(addr, value, 0xffff);
}

void z8002_device::cycles(int cycles)
{
	m_icount -= cycles;
}

void z8002_device::PUSH_PC()
{
	PUSHW(SP, m_pc);        /* save current pc */
}

uint32_t z8002_device::GET_PC(uint32_t VEC)
{
	return RDMEM_W(m_data, VEC + 2);
}

uint32_t z8002_device::get_reset_pc()
{
	return RDMEM_W(m_program, 4);
}

uint16_t z8002_device::GET_FCW(uint32_t VEC)
{
	return RDMEM_W(m_data, VEC);
}

uint32_t z8002_device::F_SEG_Z8001()
{
	return 0;
}

uint32_t z8002_device::PSA_ADDR()
{
	return m_psapoff;
}

void z8002_device::Interrupt()
{
	uint16_t fcw = m_fcw;

	if (m_irq_req & Z8000_RESET)
	{
		m_pc = get_reset_pc(); /* get reset m_pc  */
		m_irq_req &= Z8000_NVI | Z8000_VI;
		CHANGE_FCW(RDMEM_W(m_program, 2)); /* get reset m_fcw */
	}
	else
	/* trap ? */
	if (m_irq_req & Z8000_EPU)
	{
		CHANGE_FCW(fcw | F_S_N | F_SEG_Z8001());/* switch to segmented (on Z8001) system mode */
		PUSH_PC();
		PUSHW(SP, fcw);       /* save current m_fcw */
		PUSHW(SP, m_op[0]);   /* for internal traps, the 1st word of the instruction is pushed */
		m_pc = GET_PC(EPU);
		m_irq_req &= ~Z8000_EPU;
		CHANGE_FCW(GET_FCW(EPU));
		LOG("Z8K ext instr trap $%04x\n", m_pc);
	}
	else
	if (m_irq_req & Z8000_TRAP)
	{
		CHANGE_FCW(fcw | F_S_N | F_SEG_Z8001());/* switch to segmented (on Z8001) system mode */
		PUSH_PC();
		PUSHW(SP, fcw);       /* save current m_fcw */
		PUSHW(SP, m_op[0]);   /* for internal traps, the 1st word of the instruction is pushed */
		m_pc = GET_PC(TRAP);
		m_irq_req &= ~Z8000_TRAP;
		CHANGE_FCW(GET_FCW(TRAP));
		LOG("Z8K priv instr trap $%04x\n", m_pc);
	}
	else
	if (m_irq_req & Z8000_SYSCALL)
	{
		CHANGE_FCW(fcw | F_S_N | F_SEG_Z8001());/* switch to segmented (on Z8001) system mode */
		PUSH_PC();
		PUSHW(SP, fcw);       /* save current m_fcw */
		PUSHW(SP, m_op[0]);   /* for internal traps, the 1st word of the instruction is pushed */
		m_pc = GET_PC(SYSCALL);
		m_irq_req &= ~Z8000_SYSCALL;
		CHANGE_FCW(GET_FCW(SYSCALL));
		LOG("Z8K syscall [$%02x/$%04x]\n", m_op[0] & 0xff, m_pc);
	}
	else
	if (m_irq_req & Z8000_NMI)
	{
		standard_irq_callback(NMI_LINE, m_pc);
		m_irq_vec = m_iack_in[1](m_pc);
		m_halt = false;

		CHANGE_FCW(fcw | F_S_N | F_SEG_Z8001());/* switch to segmented (on Z8001) system mode */
		PUSH_PC();
		PUSHW(SP, fcw);       /* save current m_fcw */
		PUSHW(SP, m_irq_vec);   /* save interrupt/trap type tag */
		m_pc = GET_PC(NMI);
		m_irq_req &= ~Z8000_NMI;
		CHANGE_FCW(GET_FCW(NMI));
		LOG("Z8K NMI $%04x\n", m_pc);
	}
	else
	if (m_irq_req & Z8000_SEGTRAP)
	{
		standard_irq_callback(SEGT_LINE, m_pc);
		m_irq_vec = m_iack_in[0](m_pc);

		CHANGE_FCW(fcw | F_S_N | F_SEG_Z8001());/* switch to segmented (on Z8001) system mode */
		PUSH_PC();
		PUSHW(SP, fcw);       /* save current m_fcw */
		PUSHW(SP, m_irq_vec);   /* save interrupt/trap type tag */
		m_pc = GET_PC(SEGTRAP);
		m_irq_req &= ~Z8000_SEGTRAP;
		CHANGE_FCW(GET_FCW(SEGTRAP));
		LOG("Z8K segtrap $%04x\n", m_pc);
	}
	else
	if ((m_irq_req & Z8000_VI) && (m_fcw & F_VIE))
	{
		standard_irq_callback(VI_LINE, m_pc);
		m_irq_vec = m_iack_in[3](m_pc);
		m_halt = false;

		CHANGE_FCW(fcw | F_S_N | F_SEG_Z8001());/* switch to segmented (on Z8001) system mode */
		PUSH_PC();
		PUSHW(SP, fcw);       /* save current m_fcw */
		PUSHW(SP, m_irq_vec);   /* save interrupt/trap type tag */
		m_pc = read_irq_vector();
		m_irq_req &= ~Z8000_VI;
		CHANGE_FCW(GET_FCW(VI));
		LOG("Z8K VI [$%04x/$%04x] fcw $%04x, pc $%04x\n", m_irq_vec, VEC00 + 2 * (m_irq_vec & 0xff), m_fcw, m_pc);
	}
	else
	if ((m_irq_req & Z8000_NVI) && (m_fcw & F_NVIE))
	{
		standard_irq_callback(NVI_LINE, m_pc);
		m_irq_vec = m_iack_in[2](m_pc);
		m_halt = false;

		CHANGE_FCW(fcw | F_S_N | F_SEG_Z8001());/* switch to segmented (on Z8001) system mode */
		PUSH_PC();
		PUSHW(SP, fcw);       /* save current m_fcw */
		PUSHW(SP, m_irq_vec);   /* save interrupt/trap type tag */
		m_pc = GET_PC(NVI);
		m_irq_req &= ~Z8000_NVI;
		CHANGE_FCW(GET_FCW(NVI));
		LOG("Z8K NVI $%04x\n", m_pc);
	}
}

uint32_t z8002_device::read_irq_vector()
{
	return RDMEM_W(m_data, VEC00 + 2 * (m_irq_vec & 0xff));
}

#include "z8000ops.hxx"
#include "z8000tbl.hxx"

void z8002_device::clear_internal_state()
{
	m_op[0] = m_op[1] = m_op[2] = m_op[3] = 0;
	m_ppc = 0;
	m_pc = 0;
	m_pc_b15 = 0;
	m_addr_b15 = 0;
	m_psapseg = 0;
	m_psapoff = 0;
	m_fcw = 0;
	m_refresh = 0;
	m_nspseg = 0;
	m_nspoff = 0;
	m_irq_req = 0;
	m_irq_vec = 0;
	m_op_valid = 0;
	m_regs.Q[0] = m_regs.Q[1] = m_regs.Q[2] = m_regs.Q[3] = 0;
	m_nmi_state = 0;
	m_irq_state[0] = m_irq_state[1] = m_irq_state[2] = 0;
	m_busreq_state = 0;
	m_busack_state = 0;
}

void z8002_device::init_tables()
{
	/* set up the zero, sign, parity lookup table */
	for (int i = 0; i < 256; i++)
		z8000_zsp[i] = ((i == 0) ? F_Z : 0) |
						((i & 128) ? F_S : 0) |
						((((i>>7)^(i>>6)^(i>>5)^(i>>4)^(i>>3)^(i>>2)^(i>>1)^i) & 1) ? 0 : F_PV);

	for (const Z8000_init *opc = table; opc->size; opc++)
		for (u32 val = opc->beg; val <= opc->end; val += opc->step)
			z8000_exec[val] = opc - table;
}

void z8002_device::execute_run()
{
	do
	{
		/* bus request pending? */
		if (m_busreq_state)
		{
			if (!m_busack_state)
			{
				m_busack_state = 1;
				m_busack_out(ASSERT_LINE);
			}
			if (m_icount > 0)
				m_icount = 0;
			m_refresh &= 0x7fff;
			return;
		}
		else if (m_busack_state)
		{
			m_busack_state = 0;
			m_busack_out(CLEAR_LINE);
		}

		/* any interrupt request pending? */
		if (m_irq_req)
			Interrupt();

		m_ppc = m_pc;
		debugger_instruction_hook(m_pc);

		if (m_halt)
		{
			debugger_wait_hook();
			m_icount = 0;
		}
		else
		{
			m_op[0] = RDOP();
			m_op_valid = 1;
			const Z8000_init &exec = table[z8000_exec[m_op[0]]];

			m_icount -= exec.cycles;
			(this->*exec.opcode)();
			m_op_valid = 0;
		}
	} while (m_icount > 0);

}

z8002_device::z8002_device(CompatBus& mem, CompatBus& io)
{
	m_cache.bus = m_opcache.bus = m_program.bus = m_data.bus = m_stack.bus = &mem;
	m_io.bus = m_sio.bus = &io;
	clear_internal_state();
	init_tables();
	m_mi = CLEAR_LINE;
	m_halt = false;
}

void z8002_device::reset()
{
	m_irq_req |= Z8000_RESET;
	m_refresh &= 0x7fff;
	m_halt = false;
}

int z8002_device::run(int cycles)
{
	m_icount = cycles;
	execute_run();
	return cycles - m_icount;
}

void z8002_device::set_input_line(int irqline, int state)
{
	if (irqline == NMI_LINE)
	{
		if (m_nmi_state == state)
			return;

		m_nmi_state = state;

		if (state != CLEAR_LINE)
		{
			m_irq_req |= Z8000_NMI;
		}
	}
	else if (irqline == BUSREQ_LINE)
	{
		m_busreq_state = state;
	}
	else if (irqline < 3)
	{
		m_irq_state[irqline] = state;
		if (irqline == NVI_LINE)
		{
			if (state == CLEAR_LINE)
			{
				if (!(m_fcw & F_NVIE))
					m_irq_req &= ~Z8000_NVI;
			}
			else
			{
				if (m_fcw & F_NVIE)
					m_irq_req |= Z8000_NVI;
			}
		}
		else if (irqline == VI_LINE)
		{
			if (state == CLEAR_LINE)
			{
				if (!(m_fcw & F_VIE))
					m_irq_req &= ~Z8000_VI;
			}
			else
			{
				if (m_fcw & F_VIE)
					m_irq_req |= Z8000_VI;
			}
		}
		else
		{
			if (state == CLEAR_LINE)
			{
				m_irq_req &= ~Z8000_SEGTRAP;
			}
			else
			{
				m_irq_req |= Z8000_SEGTRAP;
			}
		}
	}
}

std::vector<uint8_t> z8002_device::save() const
{
	std::vector<uint8_t> v;
	auto put = [&](const void* p, size_t n) { const uint8_t* b = (const uint8_t*)p; v.insert(v.end(), b, b + n); };
	put(m_op, sizeof m_op); put(&m_ppc, 4); put(&m_pc, 4); put(&m_pc_b15, 1); put(&m_psapseg, 2); put(&m_psapoff, 2);
	put(&m_fcw, 2); put(&m_refresh, 2); put(&m_nspseg, 2); put(&m_nspoff, 2); put(&m_irq_req, 1); put(&m_irq_vec, 2);
	put(&m_op_valid, 4); put(&m_regs, sizeof m_regs); put(&m_nmi_state, sizeof m_nmi_state); put(m_irq_state, sizeof m_irq_state);
	put(&m_busreq_state, sizeof(int)); put(&m_busack_state, sizeof(int)); put(&m_mi, sizeof(int)); put(&m_halt, sizeof m_halt);
	return v;
}

bool z8002_device::load(const std::vector<uint8_t>& v)
{
	size_t at = 0;
	bool ok = true;
	auto get = [&](void* p, size_t n) { if (at + n > v.size()) { ok = false; return; } std::memcpy(p, v.data() + at, n); at += n; };
	get(m_op, sizeof m_op); get(&m_ppc, 4); get(&m_pc, 4); get(&m_pc_b15, 1); get(&m_psapseg, 2); get(&m_psapoff, 2);
	get(&m_fcw, 2); get(&m_refresh, 2); get(&m_nspseg, 2); get(&m_nspoff, 2); get(&m_irq_req, 1); get(&m_irq_vec, 2);
	get(&m_op_valid, 4); get(&m_regs, sizeof m_regs); get(&m_nmi_state, sizeof m_nmi_state); get(m_irq_state, sizeof m_irq_state);
	get(&m_busreq_state, sizeof(int)); get(&m_busack_state, sizeof(int)); get(&m_mi, sizeof(int)); get(&m_halt, sizeof m_halt);
	return ok && at == v.size();
}
