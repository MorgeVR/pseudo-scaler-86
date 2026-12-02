// Fujitsu MB88xx 4-bit MCU (MB8843 / MB8844 / ...): MAME's mb88xx core
// (Ernesto Corvi, BSD-3-Clause), adapted with std::function ports.
#pragma once
#include <cstdint>
#include <algorithm>
#include <cstring>
#include <functional>
#include <vector>

#include "mame_compat.h"

enum { MB88XX_IRQ_LINE = 0, MB88XX_TC_LINE };

class mb88_cpu_device {
public:
	mb88_cpu_device(int program_bits, int data_bits);
	void set_rom(const uint8_t* rom, size_t size);
	int run(int cycles);                       // instruction cycles (clock / 6)
	void set_input_line(int line, int state) { execute_set_input(line, state); }
	void set_reset_line(bool asserted);
	bool in_reset() const { return m_in_reset; }

	// ports
	std::function<u8()> m_read_k = [] { return u8(0); };
	std::function<void(offs_t, u8, u8)> m_write_o_cb = [](offs_t, u8, u8) {};
	std::function<void(u8)> m_write_p = [](u8) {};
	std::function<u8()> m_read_r[4] = {[] { return u8(0); }, [] { return u8(0); }, [] { return u8(0); }, [] { return u8(0); }};
	std::function<void(u8)> m_write_r[4] = {[](u8) {}, [](u8) {}, [](u8) {}, [](u8) {}};
	std::function<int()> m_read_si = [] { return 0; };

	// state for save states (everything is POD)
	struct State;

	u8 m_PC = 0, m_PA = 0;
	u16 m_SP[4] = {};
	u8 m_SI = 0, m_A = 0, m_X = 0, m_Y = 0, m_st = 1, m_zf = 0, m_cf = 0, m_vf = 0, m_sf = 0, m_if = 0;
	u8 m_pio = 0, m_TH = 0, m_TL = 0, m_TP = 0, m_ctr = 0, m_SB = 0;
	u16 m_SBcount = 0;
	u8 m_pla_bits = 8;
	u8 m_o_output = 0;
	u8 m_pending_irq = 0;
	bool m_in_irq = false;
	bool m_serial_on = false;
	bool m_in_reset = false;
	int m_icount = 0;
	u8 m_ram[128];
	// save / load: the block from m_PC to m_icount plus RAM
	std::vector<uint8_t> save() const
	{
		std::vector<uint8_t> v;
		auto put = [&](const void* p, size_t n) { const uint8_t* b = (const uint8_t*)p; v.insert(v.end(), b, b + n); };
		put(&m_PC, 1); put(&m_PA, 1); put(m_SP, sizeof m_SP); put(&m_SI, 1); put(&m_A, 1); put(&m_X, 1); put(&m_Y, 1);
		put(&m_st, 1); put(&m_zf, 1); put(&m_cf, 1); put(&m_vf, 1); put(&m_sf, 1); put(&m_if, 1); put(&m_pio, 1); put(&m_TH, 1);
		put(&m_TL, 1); put(&m_TP, 1); put(&m_ctr, 1); put(&m_SB, 1); put(&m_SBcount, 2); put(&m_o_output, 1); put(&m_pending_irq, 1);
		put(&m_in_irq, 1); put(&m_serial_on, 1); put(&m_in_reset, 1); put(m_ram, sizeof m_ram);
		return v;
	}
	bool load(const std::vector<uint8_t>& v)
	{
		size_t at = 0; bool ok = true;
		auto get = [&](void* p, size_t n) { if (at + n > v.size()) { ok = false; return; } std::memcpy(p, v.data() + at, n); at += n; };
		get(&m_PC, 1); get(&m_PA, 1); get(m_SP, sizeof m_SP); get(&m_SI, 1); get(&m_A, 1); get(&m_X, 1); get(&m_Y, 1);
		get(&m_st, 1); get(&m_zf, 1); get(&m_cf, 1); get(&m_vf, 1); get(&m_sf, 1); get(&m_if, 1); get(&m_pio, 1); get(&m_TH, 1);
		get(&m_TL, 1); get(&m_TP, 1); get(&m_ctr, 1); get(&m_SB, 1); get(&m_SBcount, 2); get(&m_o_output, 1); get(&m_pending_irq, 1);
		get(&m_in_irq, 1); get(&m_serial_on, 1); get(&m_in_reset, 1); get(m_ram, sizeof m_ram);
		return ok && at == v.size();
	}

private:
	void m_write_o(offs_t o, u8 v, u8 mask) { m_write_o_cb(o, v, mask); }
	void standard_irq_callback(int, u16) {}
	void debugger_instruction_hook(u16) {}
	u16 GETPC_dbg() const { return 0; }
	void device_reset();
	void execute_run();
	void execute_set_input(int inputnum, int state);
	void serial_timer();
	void write_pla(u8 index);
	void pio_enable(u8 newpio);
	void increment_timer();
	void burn_cycles(int cycles);

	u8* m_pla_data = nullptr;
	u8 m_rom[2048];
	const u32 m_rom_mask, m_ram_mask;
};
