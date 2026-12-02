// Fujitsu MB88xx: MAME's mb88xx core (Ernesto Corvi, BSD-3-Clause) on
// mame_compat.h; the serial timer runs off the instruction cycles.
#include <algorithm>
#include <cstring>
#include <cstdint>
#include "mb88.h"

#define SERIAL_PRESCALE         6       /* guess */
#define TIMER_PRESCALE          32      /* guess */

#define SERIAL_DISABLE_THRESH   1000    /* at this value, we give up driving the serial port */

#define INT_CAUSE_SERIAL        0x01
#define INT_CAUSE_TIMER         0x02
#define INT_CAUSE_EXTERNAL      0x04


/***************************************************************************
    MACROS
***************************************************************************/



#define TEST_ST()           (m_st & 1)
#define TEST_ZF()           (m_zf & 1)
#define TEST_CF()           (m_cf & 1)
#define TEST_VF()           (m_vf & 1)
#define TEST_SF()           (m_sf & 1)
#define TEST_IF()           (m_if & 1)

#define UPDATE_ST_C(v)      m_st = (v & 0x10) ? 0 : 1
#define UPDATE_ST_Z(v)      m_st = (v == 0) ? 0 : 1

#define UPDATE_CF(v)        m_cf = ((v & 0x10) == 0) ? 0 : 1
#define UPDATE_ZF(v)        m_zf = (v != 0) ? 0 : 1

#define GETPC()             (((int)m_PA << 6) + m_PC)
#define GETEA()             ((m_X << 4) + m_Y)

#define INCPC()             do { m_PC++; if (m_PC >= 0x40) { m_PC = 0; m_PA++; } } while (0)



#define READOP(a)           (m_rom[(a) & m_rom_mask])
#define RDMEM(a)            (m_ram[(a) & m_ram_mask] & 0x0f)
#define WRMEM(a,v)          (m_ram[(a) & m_ram_mask] = (v) & 0x0f)

void mb88_cpu_device::serial_timer()
{
	m_SBcount++;

	// if we get too many interrupts with no servicing, disable the timer until somebody does something
	if (m_SBcount >= SERIAL_DISABLE_THRESH)
		m_serial_on = false;

	// only read if not full; this is needed by the Namco 52xx to ensure that
	// the program can write to S and recover the value even if serial is enabled
	if (!m_sf)
	{
		m_SB = (m_SB >> 1) | (m_read_si() ? 8 : 0);

		if (m_SBcount >= 4)
		{
			m_sf = 1;
			m_pending_irq |= INT_CAUSE_SERIAL;
		}
	}
}

void mb88_cpu_device::device_reset()
{
	// zero registers and flags
	m_PC = 0;
	m_PA = 0;
	m_SP[0] = m_SP[1] = m_SP[2] = m_SP[3] = 0;
	m_SI = 0;
	m_A = 0;
	m_X = 0;
	m_Y = 0;
	m_st = 1; // start off with st=1
	m_zf = 0;
	m_cf = 0;
	m_vf = 0;
	m_sf = 0;
	m_pio = 0;
	m_TH = 0;
	m_TL = 0;
	m_TP = 0;
	m_SB = 0;
	m_SBcount = 0;
	m_pending_irq = 0;
	m_in_irq = 0;
}

void mb88_cpu_device::write_pla(u8 index)
{
	u8 mask = 0xff;

	if (m_pla_bits == 8)
	{
		const u8 shift = (index & 0x10) ? 4 : 0;
		mask = 0xf << shift;
		m_o_output = (m_o_output & ~mask) | (index << shift & mask);
	}
	else
	{
		// if the driver hasn't supplied PLA data, just output the index
		if (m_pla_data)
			m_o_output = m_pla_data[index];
		else
			m_o_output = index;
	}

	m_write_o(0, m_o_output, mask);
}

void mb88_cpu_device::execute_set_input(int inputnum, int state)
{
	state = state ? 1 : 0;

	switch (inputnum)
	{
		case MB88XX_IRQ_LINE:
			// On rising edge trigger interrupt.
			// Note this is a logical level, the actual pin is high-to-low voltage triggered.
			if (!m_if && state && (m_pio & INT_CAUSE_EXTERNAL))
				m_pending_irq |= INT_CAUSE_EXTERNAL;

			m_if = state;
			break;

		case MB88XX_TC_LINE:
			// on a falling clock, increment the timer, but only if enabled
			if (m_ctr && !state && (m_pio & 0x40))
				increment_timer();

			m_ctr = state;
			break;

		default:
			break;
	}
}

void mb88_cpu_device::pio_enable(u8 newpio)
{
	// if the serial state has changed, configure the timer
	if ((m_pio ^ newpio) & 0x30)
	{
		if ((newpio & 0x30) == 0)
			m_serial_on = false;
		else if ((newpio & 0x30) == 0x20)
			m_serial_on = true;
		else
			(void)("mb88xx: pio_enable set serial enable to unsupported value %02X\n", newpio & 0x30);
	}

	m_pio = newpio;
}

void mb88_cpu_device::increment_timer()
{
	m_TL = (m_TL + 1) & 0x0f;
	if (m_TL == 0)
	{
		m_TH = (m_TH + 1) & 0x0f;
		if (m_TH == 0)
		{
			m_vf = 1;
			m_pending_irq |= INT_CAUSE_TIMER;
		}
	}
}

void mb88_cpu_device::burn_cycles(int cycles)
{
	m_icount -= cycles;
	// serial clock: clock / 6 = one tick per instruction cycle
	if (m_serial_on)
		for (int i = 0; i < cycles && m_serial_on; ++i) serial_timer();

	// internal clock enable
	if (m_pio & 0x80)
	{
		m_TP += cycles;
		while (m_TP >= TIMER_PRESCALE)
		{
			m_TP -= TIMER_PRESCALE;
			increment_timer();
		}
	}

	// process pending interrupts
	if (!m_in_irq && m_pending_irq & m_pio)
	{
		m_in_irq = true;
		u16 intpc = GETPC();

		m_SP[m_SI] = intpc;
		m_SP[m_SI] |= TEST_CF() << 15;
		m_SP[m_SI] |= TEST_ZF() << 14;
		m_SP[m_SI] |= TEST_ST() << 13;
		m_SI = (m_SI + 1) & 3;

		// the datasheet doesn't mention interrupt vectors but the Arabian MCU program expects the following
		if (m_pending_irq & m_pio & INT_CAUSE_EXTERNAL)
		{
			standard_irq_callback(0, intpc);
			m_PC = 0x02;
		}
		else if (m_pending_irq & m_pio & INT_CAUSE_TIMER)
		{
			standard_irq_callback(1, intpc);
			m_PC = 0x04;
		}
		else if (m_pending_irq & m_pio & INT_CAUSE_SERIAL)
		{
			standard_irq_callback(2, intpc);
			m_PC = 0x06;
		}

		m_PA = 0x00;
		m_st = 1;
		m_pending_irq = 0;

		burn_cycles(3); // ?
	}
}

void mb88_cpu_device::execute_run()
{
	while (m_icount > 0)
	{
		u8 opcode, arg, oc;

		// fetch the opcode
		debugger_instruction_hook(GETPC());
		opcode = READOP(GETPC());

		// increment the PC
		INCPC();

		// start with instruction doing 1 cycle
		oc = 1;

		switch (opcode)
		{
			case 0x00: // nop ZCS:...
				m_st = 1;
				break;

			case 0x01: // outO ZCS:...
				write_pla(TEST_CF() << 4 | m_A);
				m_st = 1;
				break;

			case 0x02: // outP ZCS:...
				m_write_p(m_A);
				m_st = 1;
				break;

			case 0x03: // outR ZCS:...
				arg = m_Y;
				m_write_r[arg & 3](m_A);
				m_st = 1;
				break;

			case 0x04: // tay ZCS:...
				m_Y = m_A;
				m_st = 1;
				break;

			case 0x05: // tath ZCS:...
				m_TH = m_A;
				m_st = 1;
				break;

			case 0x06: // tatl ZCS:...
				m_TL = m_A;
				m_st = 1;
				break;

			case 0x07: // tas ZCS:...
				m_SB = m_A;
				m_st = 1;
				break;

			case 0x08: // icy ZCS:x.x
				m_Y++;
				UPDATE_ST_C(m_Y);
				m_Y &= 0x0f;
				UPDATE_ZF(m_Y);
				break;

			case 0x09: // icm ZCS:x.x
				arg = RDMEM(GETEA());
				arg++;
				UPDATE_ST_C(arg);
				arg &= 0x0f;
				UPDATE_ZF(arg);
				WRMEM(GETEA(), arg);
				break;

			case 0x0a: // stic ZCS:x.x
				WRMEM(GETEA(), m_A);
				m_Y++;
				UPDATE_ST_C(m_Y);
				m_Y &= 0x0f;
				UPDATE_ZF(m_Y);
				break;

			case 0x0b: // x ZCS:x..
				arg = RDMEM(GETEA());
				WRMEM(GETEA(), m_A);
				m_A = arg;
				UPDATE_ZF(m_A);
				m_st = 1;
				break;

			case 0x0c: // rol ZCS:xxx
				m_A <<= 1;
				m_A |= TEST_CF();
				UPDATE_ST_C(m_A);
				m_cf = m_st ^ 1;
				m_A &= 0x0f;
				UPDATE_ZF(m_A);
				break;

			case 0x0d: // l ZCS:x..
				m_A = RDMEM(GETEA());
				UPDATE_ZF(m_A);
				m_st = 1;
				break;

			case 0x0e: // adc ZCS:xxx
				arg = RDMEM(GETEA());
				arg += m_A;
				arg += TEST_CF();
				UPDATE_ST_C(arg);
				m_cf = m_st ^ 1;
				m_A = arg & 0x0f;
				UPDATE_ZF(m_A);
				break;

			case 0x0f: // and ZCS:x.x
				m_A &= RDMEM(GETEA());
				UPDATE_ZF(m_A);
				m_st = m_zf ^ 1;
				break;

			case 0x10: // daa ZCS:.xx
				if (TEST_CF() || m_A > 9) m_A += 6;
				UPDATE_ST_C(m_A);
				m_cf = m_st ^ 1;
				m_A &= 0x0f;
				break;

			case 0x11: // das ZCS:.xx
				if (TEST_CF() || m_A > 9) m_A += 10;
				UPDATE_ST_C(m_A);
				m_cf = m_st ^ 1;
				m_A &= 0x0f;
				break;

			case 0x12: // inK ZCS:x..
				m_A = m_read_k() & 0x0f;
				UPDATE_ZF(m_A);
				m_st = 1;
				break;

			case 0x13: // inR ZCS:x..
				arg = m_Y;
				m_A = m_read_r[arg & 3]() & 0x0f;
				UPDATE_ZF(m_A);
				m_st = 1;
				break;

			case 0x14: // tya ZCS:x..
				m_A = m_Y;
				UPDATE_ZF(m_A);
				m_st = 1;
				break;

			case 0x15: // ttha ZCS:x..
				m_A = m_TH;
				UPDATE_ZF(m_A);
				m_st = 1;
				break;

			case 0x16: // ttla ZCS:x..
				m_A = m_TL;
				UPDATE_ZF(m_A);
				m_st = 1;
				break;

			case 0x17: // tsa ZCS:x..
				m_A = m_SB;
				UPDATE_ZF(m_A);
				m_st = 1;
				break;

			case 0x18: // dcy ZCS:..x
				m_Y--;
				UPDATE_ST_C(m_Y);
				m_Y &= 0x0f;
				break;

			case 0x19: // dcm ZCS:x.x
				arg = RDMEM(GETEA());
				arg--;
				UPDATE_ST_C(arg);
				arg &= 0x0f;
				UPDATE_ZF(arg);
				WRMEM(GETEA(), arg);
				break;

			case 0x1a: // stdc ZCS:x.x
				WRMEM(GETEA(), m_A);
				m_Y--;
				UPDATE_ST_C(m_Y);
				m_Y &= 0x0f;
				UPDATE_ZF(m_Y);
				break;

			case 0x1b: // xx ZCS:x..
				arg = m_X;
				m_X = m_A;
				m_A = arg;
				UPDATE_ZF(m_A);
				m_st = 1;
				break;

			case 0x1c: // ror ZCS:xxx
				m_A |= TEST_CF() << 4;
				UPDATE_ST_C(m_A << 4);
				m_cf = m_st ^ 1;
				m_A >>= 1;
				m_A &= 0x0f;
				UPDATE_ZF(m_A);
				break;

			case 0x1d: // st ZCS:x..
				WRMEM(GETEA(), m_A);
				m_st = 1;
				break;

			case 0x1e: // sbc ZCS:xxx
				arg = RDMEM(GETEA());
				arg -= m_A;
				arg -= TEST_CF();
				UPDATE_ST_C(arg);
				m_cf = m_st ^ 1;
				m_A = arg & 0x0f;
				UPDATE_ZF(m_A);
				break;

			case 0x1f: // or ZCS:x.x
				m_A |= RDMEM(GETEA());
				UPDATE_ZF(m_A);
				m_st = m_zf ^ 1;
				break;

			case 0x20: // setR ZCS:...
				arg = m_read_r[m_Y >> 2]() & 0x0f;
				m_write_r[m_Y >> 2](arg | (1 << (m_Y & 3)));
				m_st = 1;
				break;

			case 0x21: // setc ZCS:.xx
				m_cf = 1;
				m_st = 1;
				break;

			case 0x22: // rstR ZCS:...
				arg = m_read_r[m_Y >> 2]() & 0x0f;
				m_write_r[m_Y >> 2](arg & ~(1 << (m_Y & 3)));
				m_st = 1;
				break;

			case 0x23: // rstc ZCS:.xx
				m_cf = 0;
				m_st = 1;
				break;

			case 0x24: // tstr ZCS:..x
				arg = m_read_r[m_Y >> 2]() & 0x0f;
				m_st = (arg & (1 << (m_Y & 3))) ? 0 : 1;
				break;

			case 0x25: // tsti ZCS:..x
				m_st = m_if ^ 1;
				break;

			case 0x26: // tstv ZCS:..x
				m_st = m_vf ^ 1;
				m_vf = 0;
				break;

			case 0x27: // tsts ZCS:..x
				m_st = m_sf ^ 1;
				if (m_sf)
				{
					// re-enable the timer if we disabled it previously
					if (m_SBcount >= SERIAL_DISABLE_THRESH)
						m_serial_on = true;
					m_SBcount = 0;
				}
				m_sf = 0;
				break;

			case 0x28: // tstc ZCS:..x
				m_st = m_cf ^ 1;
				break;

			case 0x29: // tstz ZCS:..x
				m_st = m_zf ^ 1;
				break;

			case 0x2a: // sts ZCS:x..
				WRMEM(GETEA(), m_SB);
				UPDATE_ZF(m_SB);
				m_st = 1;
				break;

			case 0x2b: // ls ZCS:x..
				m_SB = RDMEM(GETEA());
				UPDATE_ZF(m_SB);
				m_st = 1;
				break;

			case 0x2c: // rts ZCS:...
				m_SI = (m_SI - 1) & 3;
				m_PC = m_SP[m_SI] & 0x3f;
				m_PA = (m_SP[m_SI] >> 6) & 0x1f;
				m_st = 1;
				break;

			case 0x2d: // neg ZCS: ..x
				m_A = (~m_A) + 1;
				m_A &= 0x0f;
				UPDATE_ST_Z(m_A);
				break;

			case 0x2e: // c ZCS:xxx
				arg = RDMEM(GETEA());
				arg -= m_A;
				UPDATE_CF(arg);
				arg &= 0x0f;
				UPDATE_ST_Z(arg);
				m_zf = m_st ^ 1;
				break;

			case 0x2f: // eor ZCS:x.x
				m_A ^= RDMEM(GETEA());
				UPDATE_ST_Z(m_A);
				m_zf = m_st ^ 1;
				break;

			case 0x30: case 0x31: case 0x32: case 0x33: // sbit ZCS:...
				arg = RDMEM(GETEA());
				WRMEM(GETEA(), arg | (1 << (opcode & 3)));
				m_st = 1;
				break;

			case 0x34: case 0x35: case 0x36: case 0x37: // rbit ZCS:...
				arg = RDMEM(GETEA());
				WRMEM(GETEA(), arg & ~(1 << (opcode & 3)));
				m_st = 1;
				break;

			case 0x38: case 0x39: case 0x3a: case 0x3b: // tbit ZCS:...
				arg = RDMEM(GETEA());
				m_st = (arg & (1 << (opcode & 3))) ? 0 : 1;
				break;

			case 0x3c: // rti ZCS:...
				// restore address and saved state flags on the top bits of the stack
				m_in_irq = false;
				m_SI = (m_SI - 1) & 3;
				m_PC = m_SP[m_SI] & 0x3f;
				m_PA = (m_SP[m_SI] >> 6) & 0x1f;
				m_st = (m_SP[m_SI] >> 13) & 1;
				m_zf = (m_SP[m_SI] >> 14) & 1;
				m_cf = (m_SP[m_SI] >> 15) & 1;
				break;

			case 0x3d: // jpa imm ZCS:..x
				m_PA = READOP(GETPC()) & 0x1f;
				m_PC = m_A * 4;
				oc++;
				m_st = 1;
				break;

			case 0x3e: // en imm ZCS:...
				pio_enable(m_pio | READOP(GETPC()));
				INCPC();
				oc++;
				m_st = 1;
				break;

			case 0x3f: // dis imm ZCS:...
				pio_enable(m_pio & ~(READOP(GETPC())));
				INCPC();
				oc++;
				m_st = 1;
				break;

			case 0x40: case 0x41: case 0x42: case 0x43: // setD ZCS:...
				arg = m_read_r[0]() & 0x0f;
				arg |= (1 << (opcode & 3));
				m_write_r[0](arg);
				m_st = 1;
				break;

			case 0x44: case 0x45: case 0x46: case 0x47: // rstD ZCS:...
				arg = m_read_r[0]() & 0x0f;
				arg &= ~(1 << (opcode & 3));
				m_write_r[0](arg);
				m_st = 1;
				break;

			case 0x48: case 0x49: case 0x4a: case 0x4b: // tstD ZCS:..x
				arg = m_read_r[2]() & 0x0f;
				m_st = (arg & (1 << (opcode & 3))) ? 0 : 1;
				break;

			case 0x4c: case 0x4d: case 0x4e: case 0x4f: // tba ZCS:..x
				m_st = (m_A & (1 << (opcode & 3))) ? 0 : 1;
				break;

			case 0x50: case 0x51: case 0x52: case 0x53: // xd ZCS:x..
				arg = RDMEM(opcode&3);
				WRMEM((opcode & 3), m_A);
				m_A = arg;
				UPDATE_ZF(m_A);
				m_st = 1;
				break;

			case 0x54: case 0x55: case 0x56: case 0x57: // xyd ZCS:x..
				arg = RDMEM((opcode & 3) + 4);
				WRMEM((opcode & 3) + 4, m_Y);
				m_Y = arg;
				UPDATE_ZF(m_Y);
				m_st = 1;
				break;

			case 0x58: case 0x59: case 0x5a: case 0x5b:
			case 0x5c: case 0x5d: case 0x5e: case 0x5f: // lxi ZCS:x..
				m_X = opcode & 7;
				UPDATE_ZF(m_X);
				m_st = 1;
				break;

			case 0x60: case 0x61: case 0x62: case 0x63:
			case 0x64: case 0x65: case 0x66: case 0x67: // call imm ZCS:..x
				arg = READOP(GETPC());
				INCPC();
				oc++;
				if (TEST_ST())
				{
					m_SP[m_SI] = GETPC();
					m_SI = (m_SI + 1) & 3;
					m_PC = arg & 0x3f;
					m_PA = ((opcode & 7) << 2) | (arg >> 6);
				}
				m_st = 1;
				break;

			case 0x68: case 0x69: case 0x6a: case 0x6b:
			case 0x6c: case 0x6d: case 0x6e: case 0x6f: // jpl imm ZCS:..x
				arg = READOP(GETPC());
				INCPC();
				oc++;
				if (TEST_ST())
				{
					m_PC = arg & 0x3f;
					m_PA = ((opcode & 7) << 2) | (arg >> 6);
				}
				m_st = 1;
				break;

			case 0x70: case 0x71: case 0x72: case 0x73:
			case 0x74: case 0x75: case 0x76: case 0x77:
			case 0x78: case 0x79: case 0x7a: case 0x7b:
			case 0x7c: case 0x7d: case 0x7e: case 0x7f: // ai ZCS:xxx
				arg = opcode & 0x0f;
				arg += m_A;
				UPDATE_ST_C(arg);
				m_cf = m_st ^ 1;
				m_A = arg & 0x0f;
				UPDATE_ZF(m_A);
				break;

			case 0x80: case 0x81: case 0x82: case 0x83:
			case 0x84: case 0x85: case 0x86: case 0x87:
			case 0x88: case 0x89: case 0x8a: case 0x8b:
			case 0x8c: case 0x8d: case 0x8e: case 0x8f: // lxi ZCS:x..
				m_Y = opcode & 0x0f;
				UPDATE_ZF(m_Y);
				m_st = 1;
				break;

			case 0x90: case 0x91: case 0x92: case 0x93:
			case 0x94: case 0x95: case 0x96: case 0x97:
			case 0x98: case 0x99: case 0x9a: case 0x9b:
			case 0x9c: case 0x9d: case 0x9e: case 0x9f: // li ZCS:x..
				m_A = opcode & 0x0f;
				UPDATE_ZF(m_A);
				m_st = 1;
				break;

			case 0xa0: case 0xa1: case 0xa2: case 0xa3:
			case 0xa4: case 0xa5: case 0xa6: case 0xa7:
			case 0xa8: case 0xa9: case 0xaa: case 0xab:
			case 0xac: case 0xad: case 0xae: case 0xaf: // cyi ZCS:xxx
				arg = (opcode & 0x0f) - m_Y;
				UPDATE_CF(arg);
				arg &= 0x0f;
				UPDATE_ST_Z(arg);
				m_zf = m_st ^ 1;
				break;

			case 0xb0: case 0xb1: case 0xb2: case 0xb3:
			case 0xb4: case 0xb5: case 0xb6: case 0xb7:
			case 0xb8: case 0xb9: case 0xba: case 0xbb:
			case 0xbc: case 0xbd: case 0xbe: case 0xbf: // ci ZCS:xxx
				arg = (opcode & 0x0f) - m_A;
				UPDATE_CF(arg);
				arg &= 0x0f;
				UPDATE_ST_Z(arg);
				m_zf = m_st ^ 1;
				break;

			default: // jmp ZCS:..x
				if (TEST_ST())
					m_PC = opcode & 0x3f;
				m_st = 1;
				break;
		}

		// update cycle count, also update interrupts, serial and timer flags
		burn_cycles(oc);
	}
}

mb88_cpu_device::mb88_cpu_device(int program_bits, int data_bits)
	: m_rom_mask((1u << program_bits) - 1), m_ram_mask((1u << data_bits) - 1)
{
	std::memset(m_ram, 0, sizeof m_ram);
	std::memset(m_rom, 0, sizeof m_rom);
	m_if = 0; m_ctr = 0; m_o_output = 0;
	device_reset();
}

void mb88_cpu_device::set_rom(const uint8_t* rom, size_t size)
{
	std::memset(m_rom, 0, sizeof m_rom);
	std::memcpy(m_rom, rom, std::min(size, sizeof m_rom));
}

int mb88_cpu_device::run(int cycles)
{
	if (m_in_reset) return cycles;
	m_icount = cycles;
	execute_run();
	return cycles - m_icount;
}

void mb88_cpu_device::set_reset_line(bool asserted)
{
	if (asserted && !m_in_reset) device_reset();
	m_in_reset = asserted;
}
