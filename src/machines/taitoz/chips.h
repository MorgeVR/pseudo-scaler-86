// Pseudo Scaler 86 - Taito Z small chips: memory helper, TC0110PCR palette,
// TC0040IOC/TC0220IOC I/O controller, TC0140SYT sound communication.
// Behaviour follows MAME (taitoic.c, taitoio.c, taitosnd.c).
#pragma once
#include <algorithm>
#include <array>
#include <cstdint>
#include <functional>
#include <vector>

#include "core/state.h"

namespace vp::taitoz {

// 16-bit big-endian memory as seen by a 68000.
struct Mem16 {
    std::vector<uint8_t> b;
    explicit Mem16(size_t bytes = 0) : b(bytes, 0) {}
    size_t size() const { return b.size(); }
    uint16_t w(size_t word) const { return uint16_t((b[word * 2] << 8) | b[word * 2 + 1]); }
    void set_w(size_t word, uint16_t v) { b[word * 2] = uint8_t(v >> 8); b[word * 2 + 1] = uint8_t(v); }
    uint8_t  r8(uint32_t a) const { return b[a]; }
    uint16_t r16(uint32_t a) const { return uint16_t((b[a] << 8) | b[a + 1]); }
    void w8(uint32_t a, uint8_t v) { b[a] = v; }
    void w16(uint32_t a, uint16_t v) { b[a] = uint8_t(v >> 8); b[a + 1] = uint8_t(v); }
    void clear() { std::fill(b.begin(), b.end(), 0); }
};

// TC0110PCR palette: 4096 entries, xBBBBBGGGGGRRRRR (or xRRRRRGGGGGBBBBB
// on boards wired with red and blue swapped, e.g. Continental Circus)
class TC0110PCR {
public:
    bool rbswap = false;
    void write_addr(uint16_t v) { addr_ = v & 0xfff; }
    void write_data(uint16_t v) { ram_[addr_] = v; rgb_[addr_] = conv(v); }
    uint16_t read_data() const { return ram_[addr_]; }
    const uint32_t* rgba() const { return rgb_.data(); }
    void reset() { addr_ = 0; ram_.fill(0); rgb_.fill(0xff000000u); }
    void save(StateWriter& w) const { w.put(addr_); w.bytes(ram_.data(), sizeof ram_); }
    void load(StateReader& r)
    {
        r.get(addr_);
        r.bytes(ram_.data(), sizeof ram_);
        for (size_t i = 0; i < ram_.size(); ++i) rgb_[i] = conv(ram_[i]);
    }

    static uint32_t to_rgba(uint16_t v)
    {
        auto c5 = [](int x) { return uint32_t((x << 3) | (x >> 2)); };
        return 0xff000000u | (c5((v >> 10) & 31) << 16) | (c5((v >> 5) & 31) << 8) | c5(v & 31);
    }

private:
    uint32_t conv(uint16_t v) const
    {
        if (rbswap) v = uint16_t((v & 0x83e0) | ((v >> 10) & 31) | ((v & 31) << 10));
        return to_rgba(v);
    }
    uint16_t addr_ = 0;
    std::array<uint16_t, 4096> ram_{};
    std::array<uint32_t, 4096> rgb_{};
};

// TC0220IOC-compatible port controller (the game board uses a TC0040IOC).
class TaitoIOC {
public:
    std::array<uint8_t, 16> port_in{}; // values returned for ports (0 DSWA,1 DSWB,2 IN0,3 IN1,7 IN2, 8+ game-specific)
    uint8_t regs[8] = {};
    uint8_t port = 0;

    uint8_t read_port_data() const
    {
        switch (port) {
            case 0: case 1: case 2: case 3: case 7: return port_in[port];
            case 4: return regs[4];
            default: return port < 16 ? port_in[port] : 0xff;
        }
    }
    void write_port_data(uint8_t v) { if (port < 8) regs[port] = v; }
    void save(StateWriter& w) const { w.bytes(regs, sizeof regs); w.put(port); }
    void load(StateReader& r) { r.bytes(regs, sizeof regs); r.get(port); }
};

// TC0140SYT: master (68000) <-> slave (Z80) command interface.
class TC0140SYT {
public:
    static constexpr uint8_t PORT01_FULL = 0x01, PORT23_FULL = 0x02,
                             PORT01_FULL_MASTER = 0x04, PORT23_FULL_MASTER = 0x08;

    // Slave side callbacks
    std::function<void(bool)> slave_reset; // assert / clear Z80 reset
    std::function<void()>     slave_nmi;   // pulse Z80 NMI

    // Called for every command byte the master sends (for logging / tooling).
    std::function<void(uint8_t)> on_command;
    // With no slave CPU attached, commands are consumed immediately so the
    // master never waits.
    bool stub = true;

    void reset();
    // master
    void master_port_w(uint8_t d) { mainmode_ = d & 0x0f; }
    void master_comm_w(uint8_t d);
    uint8_t master_comm_r();
    // slave
    void slave_port_w(uint8_t d) { submode_ = d & 0x0f; }
    void slave_comm_w(uint8_t d);
    uint8_t slave_comm_r();

    uint32_t commands_seen = 0;

    void save(StateWriter& w) const
    {
        w.bytes(slavedata_, 4); w.bytes(masterdata_, 4);
        w.put(mainmode_); w.put(submode_); w.put(status_); w.put(nmi_enabled_); w.put(nmi_req_);
    }
    void load(StateReader& r)
    {
        r.bytes(slavedata_, 4); r.bytes(masterdata_, 4);
        r.get(mainmode_); r.get(submode_); r.get(status_); r.get(nmi_enabled_); r.get(nmi_req_);
    }

private:
    void update_nmi();
    uint8_t slavedata_[4] = {}, masterdata_[4] = {};
    uint8_t mainmode_ = 0, submode_ = 0, status_ = 0;
    bool nmi_enabled_ = false, nmi_req_ = false;
};

} // namespace vp::taitoz
