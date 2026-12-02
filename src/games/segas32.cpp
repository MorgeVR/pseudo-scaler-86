#include <array>
#include <vector>
#include <string>
#include <memory>
#include <cstdint>
#include "games/segas32.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <map>
#include <cstdlib>
#include <filesystem>
#include <stdexcept>

#include "core/log.h"
#include "core/state.h"
#include "v60.h"
#include "video/canvas.h"
#include "video/road_feel.h"

namespace vp {

using L = LoadType;
#include "games/gen/segas32_roms.inc"

static constexpr int MAIN_CLOCK = 32215900;
static constexpr int V60_CLOCK = MAIN_CLOCK / 2;
static constexpr int LINES = 262;
static constexpr int VIS_LINES = 224;
static constexpr int SCREEN_W = 320;

// ---------------------------------------------------------------------------
// 93C46 serial EEPROM, 64 x 16 bits (MAME eeprom_serial_93cxx)
// ---------------------------------------------------------------------------
struct Eeprom93c46 {
    uint16_t data[64];
    bool cs = false, clk = false, di = false, do_ = true;
    bool write_enable = false;
    int bits = 0;           // command bits received
    uint32_t shift = 0;
    int state = 0;          // 0 wait start, 1 command, 2 data in (write), 3 read out
    int addr = 0, cmd = 0, outcount = 0;
    uint16_t outword = 0;

    Eeprom93c46() { std::fill(std::begin(data), std::end(data), uint16_t(0xffff)); }

    void reset_state() { bits = 0; shift = 0; state = 0; }

    void cs_w(bool v)
    {
        if (!v) { reset_state(); do_ = true; }
        if (v && !cs) reset_state();
        cs = v;
    }

    void clk_w(bool v)
    {
        const bool rising = v && !clk;
        clk = v;
        if (!cs || !rising) return;
        switch (state) {
            case 0: // start bit
                if (di) { state = 1; bits = 0; shift = 0; }
                break;
            case 1: // 2-bit opcode + 6-bit address
                shift = (shift << 1) | (di ? 1 : 0);
                if (++bits == 8) {
                    cmd = int(shift >> 6) & 3;
                    addr = int(shift & 0x3f);
                    bits = 0;
                    shift = 0;
                    switch (cmd) {
                        case 2: // READ: a dummy 0, then the word
                            outword = data[addr];
                            outcount = 0;
                            do_ = false;
                            state = 3;
                            break;
                        case 1: // WRITE
                            state = 2;
                            break;
                        case 3: // ERASE
                            if (write_enable) data[addr] = 0xffff;
                            do_ = true;
                            state = 4;
                            break;
                        case 0:
                            switch (addr >> 4) {
                                case 0: write_enable = false; state = 4; break;               // EWDS
                                case 3: write_enable = true; state = 4; break;                // EWEN
                                case 2: if (write_enable) std::fill(std::begin(data), std::end(data), uint16_t(0xffff)); state = 4; break; // ERAL
                                case 1: state = 2; break;                                     // WRAL
                            }
                            break;
                    }
                }
                break;
            case 2: // 16 data bits
                shift = (shift << 1) | (di ? 1 : 0);
                if (++bits == 16) {
                    if (write_enable) {
                        if (cmd == 1) data[addr] = uint16_t(shift);
                        else std::fill(std::begin(data), std::end(data), uint16_t(shift));
                    }
                    do_ = true;   // ready at once
                    state = 4;
                }
                break;
            case 3: // read out, MSB first, then the following words
                do_ = (outword >> (15 - outcount)) & 1;
                if (++outcount == 16) { outcount = 0; addr = (addr + 1) & 0x3f; outword = data[addr]; }
                break;
            default: break;
        }
    }
};

// ---------------------------------------------------------------------------
// One System 32 board
// ---------------------------------------------------------------------------
class S32Board : public V60Bus {
public:
    S32Board(Sega32& owner, bool sub, const std::vector<uint8_t>& rom, const std::vector<uint8_t>& snd, const std::vector<uint8_t>& tiles,
             const std::vector<uint8_t>& sprites)
        : owner_(owner), sub_(sub), rom_(rom)
    {
        video.attach(&tiles, &sprites);
        sound.attach(&snd);
        sound.set_audio(!sub);
        sound.on_v60_irq = [this] { signal_irq(2); };   // MAIN_IRQ_SOUND
        cpu = std::make_unique<v60_device>(*this, io_);
        cpu->irq_vector = [this] { return irq_callback(); };
        reset();
    }

    void reset()
    {
        ram_.fill(0);
        std::memset(irq_control_, 0xff, sizeof irq_control_);
        timer_left_[0] = timer_left_[1] = -1;
        io_dir_ = 0;
        std::memset(io_latch_, 0, sizeof io_latch_);
        io_cnt_ = 0;
        adc_shift_ = 0;
        std::memset(link_ram_, 0, sizeof link_ram_);
        link_cn_ = link_fg_ = 0;
        video.reset();
        sound.reset();
        sound.set_reset_line(true);
        cpu->reset();
        cpu->set_irq_line(CLEAR_LINE);
        v60_acc_ = z80_acc_ = 0;
    }

    // ---- interrupt controller (MAME update_irq_state etc.)
    void update_irq()
    {
        const uint8_t effirq = irq_control_[7] & ~irq_control_[6] & 0x1f;
        cpu->set_irq_line(effirq ? ASSERT_LINE : CLEAR_LINE);
    }
    void signal_irq(int which)
    {
        if (which >= 0 && which < 5) irq_control_[7] |= uint8_t(1 << which);
        update_irq();
    }
    uint8_t irq_callback()
    {
        const uint8_t effirq = irq_control_[7] & ~irq_control_[6] & 0x1f;
        for (int v = 0; v < 5; v++)
            if ((effirq >> v) & 1) return irq_control_[v];
        return 0;
    }
    void int_control_w(int offset, uint8_t data)
    {
        switch (offset) {
            case 0: case 1: case 2: case 3: case 4: case 5: irq_control_[offset] = data; break;
            case 6: irq_control_[offset] = data; update_irq(); break;
            case 7: irq_control_[offset] &= data; update_irq(); break;
            case 8: case 9: {
                irq_control_[offset] = data;
                const int duration = irq_control_[8] | ((irq_control_[9] << 8) & 0xf00);
                if (duration) timer_left_[0] = double(0x800) * duration;   // ticks of MAIN_CLOCK / 2 = V60 cycles
                break;
            }
            case 10: case 11: {
                irq_control_[offset] = data;
                const int duration = irq_control_[10] | ((irq_control_[11] << 8) & 0xf00);
                if (duration) timer_left_[1] = double(0x100) * duration * double(V60_CLOCK) / (50000000.0 / 16);
                break;
            }
            case 12: case 13: case 14: case 15: sound.v60_irq(); break;
            default: break;
        }
    }

    // ---- 315-5296 I/O chip
    uint8_t io_port_in(int port) const
    {
        switch (port) {
            case 0: return in_pa;
            case 1: return 0xff;
            case 2: return 0xff;
            case 4: return in_pe;
            case 5: return uint8_t((in_pf & 0x7f) | (eeprom.do_ ? 0x80 : 0));
            default: return 0xff;
        }
    }
    uint8_t io_r(int off)
    {
        off &= 0x3f;
        if (off < 8) return ((io_dir_ >> off) & 1) ? io_latch_[off] : io_port_in(off);
        switch (off) {
            case 0x8: return 'S';
            case 0x9: return 'E';
            case 0xa: return 'G';
            case 0xb: return 'A';
            case 0xc: case 0xe: return io_cnt_;
            case 0xd: case 0xf: return io_dir_;
            default: return 0xff;
        }
    }
    void io_out(int port, uint8_t data)
    {
        if (port == 3) {
            // EEPROM: DI bit 7, CS bit 5, CLK bit 6
            eeprom.di = (data >> 7) & 1;
            eeprom.cs_w((data >> 5) & 1);
            eeprom.clk_w((data >> 6) & 1);
        } else if (port == 7) {
            video.set_tilebank_external(data);
        }
    }
    void io_w(int off, uint8_t data)
    {
        off &= 0x3f;
        if (off < 8) {
            if ((io_dir_ >> off) & 1) io_out(off, data);
            io_latch_[off] = data;
            return;
        }
        if (off == 0xe) {
            // CNT1: display enable; CNT2: sound CPU reset (inverted)
            video.set_display_enable((data >> 1) & 1);
            sound.set_reset_line(!((data >> 2) & 1));
            io_cnt_ = data;
        } else if (off == 0xf) {
            for (int i = 0; i < 8; i++)
                if (((io_dir_ ^ data) >> i) & 1) io_out(i, ((data >> i) & 1) ? io_latch_[i] : 0);
            io_dir_ = data;
        }
    }

    // ---- V60 bus (16-bit little endian)
    uint16_t read16(uint32_t a) override
    {
        a &= 0xffffff;
        if (a < 0x200000) return uint16_t(rom_[a] | (rom_[a + 1] << 8));
        if (a >= 0xf00000) { const uint32_t o = (a - 0xf00000) & 0x1fffff; return uint16_t(rom_[o] | (rom_[o + 1] << 8)); }
        switch (a >> 20) {
            case 0x2: { const uint32_t o = a & 0xfffe; return uint16_t(ram_[o] | (ram_[o + 1] << 8)); }
            case 0x3: return video.videoram_r(int((a & 0x1ffff) >> 1));
            case 0x4: return video.spriteram_r(int((a & 0x1ffff) >> 1));
            case 0x5: return uint16_t(0xff00 | video.sprite_control_r(int((a & 0xf) >> 1)));
            case 0x6:
                if ((a & 0x10000) == 0) return video.palette_r(int((a & 0xffff) >> 1));
                return video.mixer_r(int((a & 0x7f) >> 1));
            case 0x7: { const int o = int(a & 0x1fff); return uint16_t(sound.shared_r(o) | (sound.shared_r(o + 1) << 8)); }
            case 0x8:
                if (twin()) {
                    if (a >= 0x810000 && a < 0x811000) return owner_.comms[(a >> 1) & 0x7ff];
                    if (a >= 0x818000 && a < 0x818004) return sub_ ? 1 : 0;
                }
                // network link board (MAME s32comm), with no other cabinet
                if (a < 0x801000) return uint16_t(0xff00 | link_ram_[(a >> 1) & 0x7ff]);
                if (a == 0x801000) return uint16_t(0xff00 | link_cn_ | 0xfe);
                if (a == 0x801002) return uint16_t(0xff00 | link_fg_ | 0x80 | 0x7e);
                return 0xffff;
            case 0xa: return 0xffff;   // F1 Exhaust Note protection (dbzvrvs_protection_r)
            case 0xc:
                if ((a & 0x7f) >= 0x50 && (a & 0x7f) < 0x58) {
                    // MSM6253: one bit per read on D7
                    const uint8_t b = (adc_shift_ & 0x80) ? 0xff : 0x7f;
                    adc_shift_ = uint8_t(adc_shift_ << 1);
                    return uint16_t(0xff00 | b);
                }
                if ((a & 0x7f) < 0x20) return uint16_t(0xff00 | io_r(int((a & 0x1f) >> 1)));
                return 0xffff;
            case 0xd:
                if (a < 0xd80000) return 0xffff;   // int_control_r: timers not readable
                return uint16_t(rand_state_ = rand_state_ * 1103515245u + 12345u) ;
            default: return 0xffff;
        }
    }
    uint8_t read8(uint32_t a) override
    {
        a &= 0xffffff;
        if ((a >> 20) == 0x7) return sound.shared_r(int(a & 0x1fff));
        if ((a >> 20) == 0x2) return ram_[a & 0xffff];
        if (a < 0x200000) return rom_[a];
        const uint16_t w = read16(a & ~1u);
        return (a & 1) ? uint8_t(w >> 8) : uint8_t(w);
    }
    void write16(uint32_t a, uint16_t v) override { write(a & 0xfffffe, v, 0xffff); }
    void write8(uint32_t a, uint8_t v) override
    {
        a &= 0xffffff;
        if (a & 1) write(a & ~1u, uint16_t(v << 8), 0xff00);
        else write(a, v, 0x00ff);
    }
    void write(uint32_t a, uint16_t v, uint16_t mask)
    {
        const bool lo = mask & 0x00ff, hi = mask & 0xff00;
        switch (a >> 20) {
            case 0x2: { const uint32_t o = a & 0xfffe; if (lo) ram_[o] = uint8_t(v); if (hi) ram_[o + 1] = uint8_t(v >> 8); return; }
            case 0x3: video.videoram_w(int((a & 0x1ffff) >> 1), v, mask); return;
            case 0x4: video.spriteram_w(int((a & 0x1ffff) >> 1), v, mask); return;
            case 0x5: if (lo) video.sprite_control_w(int((a & 0xf) >> 1), uint8_t(v)); return;
            case 0x6:
                if ((a & 0x10000) == 0) video.palette_w(int((a & 0xffff) >> 1), v, mask);
                else video.mixer_w(int((a & 0x7f) >> 1), v, mask);
                return;
            case 0x7: { const int o = int(a & 0x1fff); if (lo) sound.shared_w(o, uint8_t(v)); if (hi) sound.shared_w(o + 1, uint8_t(v >> 8)); return; }
            case 0x8:
                if (twin() && a >= 0x810000 && a < 0x811000) { uint16_t& c = owner_.comms[(a >> 1) & 0x7ff]; c = uint16_t((c & ~mask) | (v & mask)); return; }
                if (a < 0x801000) { if (lo) link_ram_[(a >> 1) & 0x7ff] = uint8_t(v); return; }
                if (a == 0x801000 && lo) {
                    link_cn_ = v & 1;
                    if (!link_cn_) link_fg_ = 0;
                    // no other cabinet answers: report the link as failed
                    // (MAME s32comm: node link status 0xff), so the game
                    // carries on as a single machine
                    else link_ram_[4] = 0xff;
                    return;
                }
                if (a == 0x801002 && lo) { if (link_cn_) link_fg_ = v & 1; return; }
                return;
            case 0xa: {
                if (!twin()) return;
                // protection (dbzvrvs_protection_w): copy a work RAM word
                const uint32_t s = 0x0044, d = 0x80c8;
                ram_[d] = ram_[s];
                ram_[d + 1] = ram_[s + 1];
                return;
            }
            case 0xc:
                if ((a & 0x7f) >= 0x50 && (a & 0x7f) < 0x58) {
                    if (lo) adc_shift_ = analog[((a & 0x7f) - 0x50) >> 1 & 3];
                    return;
                }
                if ((a & 0x7f) < 0x20 && lo) io_w(int((a & 0x1f) >> 1), uint8_t(v));
                return;
            case 0xd:
                if (a < 0xd80000) {
                    if (lo) int_control_w(int(a & 0xf), uint8_t(v));
                    if (hi) int_control_w(int((a & 0xf) | 1), uint8_t(v >> 8));
                }
                return;
            default: return;
        }
    }

    // ---- frame
    void run_line(int line)
    {
        if (line == VIS_LINES) {
            video.latch_frame();
            signal_irq(0);        // VBSTART
            if (owner_.title() == S32Title::F1Lap) {
                // F1 Super Lap protection (MAME f1lap_fd1149_vblank)
                ram_[0xf7c6] = 0;
                if (ram_[0xee81] == 0xff) ram_[0xee81] = 0;
            }
        }
        if (line == 0) signal_irq(1);   // VBSTOP (end of VBLANK)
        if (line == 1) video.update_sprites();
        v60_acc_ += double(V60_CLOCK) / 60.0 / LINES;
        z80_acc_ += double(sega::S32Sound::CLOCK) / 60.0 / LINES;
        const int vc = int(v60_acc_);
        const int zc = int(z80_acc_);
        v60_acc_ -= vc;
        z80_acc_ -= zc;
        // interleave in quarter lines for the shared RAM handshakes
        for (int q = 0; q < 4; ++q) {
            const int c = vc / 4 + (q == 3 ? vc % 4 : 0);
            cpu->run(c);
            for (int t = 0; t < 2; ++t) {
                if (timer_left_[t] < 0) continue;
                timer_left_[t] -= c;
                if (timer_left_[t] <= 0) { timer_left_[t] = -1; signal_irq(3 + t); }
            }
            sound.run(zc / 4 + (q == 3 ? zc % 4 : 0));
        }
    }

    void save(StateWriter& w) const
    {
        w.blob(cpu->save());
        w.put(ram_);
        w.bytes(irq_control_, sizeof irq_control_);
        w.put(timer_left_);
        w.put(io_dir_); w.bytes(io_latch_, sizeof io_latch_); w.put(io_cnt_);
        w.put(adc_shift_);
        w.bytes(link_ram_, sizeof link_ram_); w.put(link_cn_); w.put(link_fg_);
        w.put(eeprom);
        w.put(v60_acc_); w.put(z80_acc_); w.put(rand_state_);
        video.save(w);
        w.blob(sound.save());
    }
    bool load(StateReader& r)
    {
        std::vector<uint8_t> c, s;
        r.blob(c);
        r.get(ram_);
        r.bytes(irq_control_, sizeof irq_control_);
        r.get(timer_left_);
        r.get(io_dir_); r.bytes(io_latch_, sizeof io_latch_); r.get(io_cnt_);
        r.get(adc_shift_);
        r.bytes(link_ram_, sizeof link_ram_); r.get(link_cn_); r.get(link_fg_);
        r.get(eeprom);
        r.get(v60_acc_); r.get(z80_acc_); r.get(rand_state_);
        video.load(r);
        r.blob(s);
        return r.ok && cpu->load(c) && sound.load(s);
    }

    const std::array<uint8_t, 0x10000>& ram() const { return ram_; }

    sega::S32Video video;
    sega::S32Sound sound;
    std::unique_ptr<v60_device> cpu;
    Eeprom93c46 eeprom;
    uint8_t in_pa = 0xff, in_pe = 0xff, in_pf = 0xff;
    uint8_t analog[4] = {0x80, 0x00, 0x00, 0xff};

private:
    struct NullIo : V60Bus {
        uint8_t read8(uint32_t) override { return 0xff; }
        uint16_t read16(uint32_t) override { return 0xffff; }
        void write8(uint32_t, uint8_t) override {}
        void write16(uint32_t, uint16_t) override {}
    } io_;
    bool twin() const { return owner_.title() == S32Title::F1en; }
    uint8_t link_ram_[0x800] = {};
    uint8_t link_cn_ = 0, link_fg_ = 0;
    Sega32& owner_;
    bool sub_;
    const std::vector<uint8_t>& rom_;
    std::array<uint8_t, 0x10000> ram_{};
    uint8_t irq_control_[16] = {};
    double timer_left_[2] = {-1, -1};
    uint8_t io_dir_ = 0, io_latch_[8] = {}, io_cnt_ = 0;
    uint8_t adc_shift_ = 0;
    double v60_acc_ = 0, z80_acc_ = 0;
    uint32_t rand_state_ = 12345;
};

// ---------------------------------------------------------------------------

struct S32GameDef {
    const char* id;
    const char* title;
    const char* year;
    const char* maker;
    std::vector<RegionSpec> (*regions)();
    const char* siblings;       // other zips that may hold shared chips
    uint32_t speed_addr;        // work RAM offset of the speed word (0: unknown)
    float speed_scale, top_kmh;
    float car_line;             // screen line at inverse depth 1 (the player's car / the road at the bonnet)
    // depth role of TEXT, NBG0-3, BITMAP: H hud, F far (sky), N near backdrop,
    // G ground plane (per line below the horizon, near backdrop above it),
    // S ground below the horizon and sky above it, C cockpit
    const char* roles;
};

static const S32GameDef& game_def(S32Title t)
{
    static const S32GameDef defs[] = {
        {"f1en", "F1 Exhaust Note (World, Rev A)", "1991", "Sega", &f1en_regions, "", 0x103a, 1.0f, 330.0f, 204.0f, "HGFNHH"},
        {"f1lap", "F1 Super Lap (World)", "1993", "Sega", &f1lap_regions, "", 0x1054, 1.0f, 330.0f, 204.0f, "HNGHFH"},
        {"radm", "Rad Mobile (World)", "1990", "Sega", &radm_regions, "radr.zip", 0xf4a0, 0.4f, 250.0f, 150.0f, "HHCCSH"},
        {"radr", "Rad Rally (World)", "1991", "Sega", &radr_regions, "radm.zip", 0xf4a0, 0.31f, 200.0f, 178.0f, "HCCCSH"},
        {"slipstrm", "Slip Stream (Brazil 950515)", "1995", "Capcom", &slipstrm_regions, "", 0x3ac6, 1.0f / 128.0f, 330.0f, 190.0f, "HFSGHH"},
    };
    return defs[int(t)];
}

Sega32::Sega32(S32Title t) : title_(t), boards_(t == S32Title::F1en ? 2 : 1)
{
    const S32GameDef& d = game_def(t);
    info_.id = d.id;
    info_.title = d.title;
    info_.year = d.year;
    info_.maker = d.maker;
    info_.native_width = SCREEN_W;   // (all of these run the 320-pixel mode; Slip Stream too)
    info_.native_height = VIS_LINES;
    info_.refresh = 60.0;
}

Sega32::~Sega32() = default;

bool Sega32::load(const std::string& rom_path, std::string& err)
{
    const S32GameDef& d = game_def(title_);
    if (!roms_.open(rom_path, err)) return false;
    {
        namespace fs = std::filesystem;
        std::string sib = d.siblings;
        size_t p = 0;
        while (p < sib.size()) {
            size_t q = sib.find(' ', p);
            if (q == std::string::npos) q = sib.size();
            const fs::path z = fs::path(rom_path).parent_path() / sib.substr(p, q - p);
            std::string e;
            if (q > p && fs::exists(z) && z != fs::path(rom_path)) roms_.add(z.string(), e);
            p = q + 1;
        }
    }
    if (!roms_.build(d.regions(), err)) return false;
    main_rom_ = roms_.region("maincpu");
    main_rom_.resize(0x200002, 0xff);
    snd_rom_ = roms_.region("soundcpu");
    tiles_ = roms_.region("tiles");
    sprites_ = roms_.region("sprites");
    eeprom_init_ = roms_.has_region("eeprom") ? roms_.region("eeprom") : std::vector<uint8_t>{};
    for (int i = 0; i < boards_; ++i) board_[i] = std::make_unique<S32Board>(*this, i == 1, main_rom_, snd_rom_, tiles_, sprites_);
    reset();
    return true;
}

void Sega32::reset()
{
    comms.fill(0xffff);
    for (int i = 0; i < boards_; ++i) {
        board_[i]->reset();
        // default settings shipped with the set (MAME's eeprom region, 16-bit big endian)
        if (eeprom_init_.size() >= 128)
            for (int w = 0; w < 64; ++w) board_[i]->eeprom.data[w] = uint16_t((eeprom_init_[size_t(w) * 2] << 8) | eeprom_init_[size_t(w) * 2 + 1]);
    }
    last_gear_ = false;
    gear_pulse_up_ = gear_pulse_down_ = 0;
}

void Sega32::take_audio(std::vector<int16_t>& out) { board_[0]->sound.take_samples(out); }

void Sega32::run_frame(const Inputs& in)
{
    S32Board& m = *board_[0];
    uint8_t pa = 0xff;
    switch (title_) {
        case S32Title::F1en:
        case S32Title::F1Lap:
            // gear paddles: the lever changing to high shifts up, back to
            // low shifts down (short pulses); F1 Exhaust Note also shifts up
            // on the turbo button, F1 Super Lap uses it for "overtake"
            if (in.gear_high != last_gear_) {
                if (in.gear_high) gear_pulse_up_ = 6;
                else gear_pulse_down_ = 6;
                last_gear_ = in.gear_high;
            }
            if (gear_pulse_up_ > 0 || (in.turbo && title_ == S32Title::F1en)) pa &= ~0x01;
            if (gear_pulse_down_ > 0) pa &= ~0x02;
            if (in.turbo && title_ == S32Title::F1Lap) pa &= ~0x04;
            if (gear_pulse_up_ > 0) --gear_pulse_up_;
            if (gear_pulse_down_ > 0) --gear_pulse_down_;
            break;
        case S32Title::RadMobile:
            if (in.turbo) pa &= ~0x02;          // lights
            break;
        case S32Title::RadRally:
        case S32Title::SlipStream:
            if (in.gear_high) pa &= ~0x01;      // gear lever
            break;
    }
    m.in_pa = pa;
    uint8_t pe = 0xff;
    if (in.service) pe &= ~0x01;
    if (in.test) pe &= ~0x02;
    if (in.coin1) pe &= ~0x04;
    if (in.coin2) pe &= ~0x08;
    if (in.start1) pe &= ~0x10;
    m.in_pe = pe;
    m.in_pf = 0xff;
    m.analog[0] = uint8_t(std::clamp(0x80 + int(std::lround(std::clamp(in.steer, -1.0f, 1.0f) * 127.0f)), 0, 255));
    m.analog[1] = uint8_t(std::lround(std::clamp(in.accel, 0.0f, 1.0f) * 255.0f));
    m.analog[2] = uint8_t(std::lround(std::clamp(in.brake, 0.0f, 1.0f) * 255.0f));
    if (boards_ > 1) {
        S32Board& s = *board_[1];
        s.in_pa = 0xff;
        s.in_pe = 0xff;
        s.in_pf = 0xff;
        s.analog[0] = 0x80;
        s.analog[1] = s.analog[2] = 0;
    }
    try {
        for (int line = 0; line < LINES; ++line)
            for (int i = 0; i < boards_; ++i) board_[i]->run_line(line);
    } catch (const std::exception& e) {
        VP_ERROR("%s: %s (pc %06x, before: %06x %06x %06x %06x %06x %06x)", info_.title.c_str(), e.what(), board_[0]->cpu->pc(),
                 board_[0]->cpu->history(1), board_[0]->cpu->history(2), board_[0]->cpu->history(3), board_[0]->cpu->history(4),
                 board_[0]->cpu->history(5), board_[0]->cpu->history(6));
        reset();
    }
}

// ---------------------------------------------------------------------------
std::vector<uint8_t> Sega32::save_state() const
{
    StateWriter w;
    w.tag((std::string("PS86-S32-") + info_.id + "-1").c_str());
    w.put(comms);
    w.put(last_gear_); w.put(gear_pulse_up_); w.put(gear_pulse_down_);
    for (int i = 0; i < boards_; ++i) board_[i]->save(w);
    return w.data;
}

bool Sega32::load_state(const std::vector<uint8_t>& data)
{
    StateReader r(data);
    r.expect((std::string("PS86-S32-") + info_.id + "-1").c_str());
    r.get(comms);
    r.get(last_gear_); r.get(gear_pulse_up_); r.get(gear_pulse_down_);
    for (int i = 0; i < boards_; ++i)
        if (!board_[i]->load(r)) return false;
    return r.ok;
}

std::vector<Game::RamRegion> Sega32::debug_ram() const
{
    return {{"work", 0x200000, board_[0]->ram().data(), board_[0]->ram().size(), false}};
}

// ---------------------------------------------------------------------------
// Rendering
// ---------------------------------------------------------------------------
float Sega32::line_inv(int y) const { return (y >= 0 && y < VIS_LINES) ? line_inv_[y] : 0.0f; }

// Depth. These games draw the road itself with sprites: wide strips, each
// scaled for its distance. The farthest strip marks the horizon; with the
// player's car (or the road at the bonnet, in the cockpit games) on line
// car_line at inverse depth 1, every line below the horizon gets
//     inv(y) = (y - horizon) / (car_line - horizon).
// The strips (and the grass plane, a zoomed tilemap) take their depth line
// by line; other sprites are grouped into objects (consecutive list
// entries drawn at the same zoom that touch) and an object stands on the
// line its lowest part reaches. The rear-view mirror (sprites clipped to
// the top strip) and the HUD stay flat.

void Sega32::begin_render(const stereo::Settings&)
{
    sega::S32Video& v = board_[0]->video;
    v.build_layers();
    v.list_sprites(frame_sprites_);
    sprite_inv_.clear();
    road_active_ = false;
    mirror_bottom_ = -1;
    for (int y = 0; y < VIS_LINES; ++y) line_inv_[y] = 0.0f;
    fb_ = Feedback{};
    horizon_ = 114.0f;
    if (!v.display_enabled()) return;

    // mirror: sprites clipped to a window at the top of the screen
    for (const auto& sp : frame_sprites_)
        if (sp.clip.max_y < 100 && sp.clip.max_x > sp.clip.min_x) mirror_bottom_ = std::max(mirror_bottom_, sp.clip.max_y);
    auto in_mirror = [&](const sega::S32Video::SpriteInfo& sp) { return sp.clip.max_y < 100; };
    auto zoom_of = [](const uint16_t* d) {
        const bool bpp8 = (d[0] >> 9) & 1;
        const int srcw = bpp8 ? (d[1] & 0x3f) : ((d[1] >> 1) & 0x3f);
        const int dstw = d[3] & 0x3ff;
        return srcw ? float(dstw) / float(srcw * (bpp8 ? 4 : 8)) : 0.0f;
    };
    auto is_strip = [&](const sega::S32Video::SpriteInfo& sp) { return sp.w >= 30 && sp.w >= 3 * sp.h && sp.y + sp.h > mirror_bottom_ + 2; };

    // the horizon: where the farthest road strip starts (the strips run
    // from there down to the bottom of the screen)
    // (robust against a stray wide sprite: the first strip top that has at
    // least two more strips starting within 20 lines below it)
    std::vector<int> tops;
    for (const auto& sp : frame_sprites_) {
        if (in_mirror(sp) || !is_strip(sp)) continue;
        if (zoom_of(sp.data) <= 0.0f || sp.y > 300 || sp.y + sp.h < 0 || sp.h > 10) continue;
        tops.push_back(std::max(sp.y, sp.clip.min_y));
    }
    std::sort(tops.begin(), tops.end());
    int strips = int(tops.size()), top = 1000;
    for (size_t i = 0; i + 2 < tops.size(); ++i)
        if (tops[i + 2] - tops[i] <= 20) { top = tops[i]; break; }
    const float car_line_def = game_def(title_).car_line;
    if (strips >= 3 && top > mirror_bottom_ && top < car_line_def - 10) {
        horizon_ = float(top) - 1.0f;
        road_active_ = true;
    }
    if (!road_active_) return;
    const float car_line = game_def(title_).car_line;
    for (int y = 0; y < VIS_LINES; ++y)
        line_inv_[y] = (y > mirror_bottom_ && y > horizon_) ? (float(y) - horizon_) / (car_line - horizon_) : 0.0f;

    // objects
    const sega::S32Video::SpriteInfo* prev = nullptr;
    float prev_zoom = -1.0f;
    std::vector<const sega::S32Video::SpriteInfo*> group;
    auto flush = [&] {
        if (group.empty()) return;
        int bottom = -1000;
        for (auto* g : group) bottom = std::max(bottom, g->y + g->h - 1);
        float inv = bottom > horizon_ + 1.0f ? (float(std::min(bottom, 260)) - horizon_) / (car_line - horizon_) : stereo::INV_NEAR_BG;
        inv = std::max(inv, stereo::INV_NEAR_BG);
        for (auto* g : group) sprite_inv_[g->data] = inv;
        group.clear();
    };
    std::vector<std::array<int, 4>> hud_boxes, car_boxes;
    for (const auto& sp : frame_sprites_) {
        if (in_mirror(sp)) { flush(); sprite_inv_[sp.data] = -2.0f; prev = nullptr; continue; }   // HUD depth
        if (is_strip(sp)) { flush(); sprite_inv_[sp.data] = -1.0f; prev = nullptr; continue; }    // per line
        const float z = zoom_of(sp.data);
        // dashboard (speedometer, course map): unscaled, in the bottom corners
        const int cx = sp.x + sp.w / 2;
        if (std::fabs(z - 1.0f) < 0.01f && (sp.y + sp.h > 120 || title_ == S32Title::F1Lap) && (cx < 80 || cx > 240)) {
            flush(); sprite_inv_[sp.data] = -2.0f; prev = nullptr;
            hud_boxes.push_back({sp.x, sp.y, sp.x + sp.w, sp.y + sp.h});
            continue;
        }
        bool same = false;
        if (prev && z > 0.0f && std::fabs(z - prev_zoom) <= 0.02f * std::max(z, prev_zoom)) {
            same = sp.x <= prev->x + prev->w + 4 && prev->x <= sp.x + sp.w + 4 && sp.y <= prev->y + prev->h + 4 && prev->y <= sp.y + sp.h + 4;
            if (!same)
                for (auto* g : group)
                    if (sp.x <= g->x + g->w + 4 && g->x <= sp.x + sp.w + 4 && sp.y <= g->y + g->h + 4 && g->y <= sp.y + sp.h + 4) { same = true; break; }
        }
        if (!same) flush();
        if (std::fabs(z - 1.0f) < 0.01f && sp.y + sp.h > 150) car_boxes.push_back({sp.x, sp.y, sp.x + sp.w, sp.y + sp.h});
        group.push_back(&sp);
        prev = &sp;
        prev_zoom = z;
    }
    flush();

    // road feel: the tarmac and kerbs on each road line of the picture
    std::vector<uint16_t> spr;
    v.draw_sprites(nullptr, nullptr, spr);
    std::vector<uint32_t> img(size_t(sega::S32Video::W) * VIS_LINES);
    v.mix(img.data(), sega::S32Video::W, [](int, int) { return 0; }, spr);
    const int sw = info_.native_width;
    road_feel(VIS_LINES, sw * 0.5f, float(sw),
              [&](int y, float& l, float& r) {
                  const uint32_t* row = img.data() + size_t(y) * sega::S32Video::W;
                  return longest_run(sw, [&](int x) {
                      for (const auto& b : hud_boxes)
                          if (x >= b[0] && x < b[2] && y >= b[1] && y < b[3]) return false;
                      for (const auto& b : car_boxes)   // the player's car stands on the road
                          if (x >= b[0] && x < b[2] && y >= b[1] && y < b[3]) return true;
                      const uint32_t c = row[x];
                      const int R = c & 0xff, G = (c >> 8) & 0xff, B = (c >> 16) & 0xff;
                      const bool grey = std::abs(R - G) < 28 && std::abs(G - B) < 28 && R > 40;
                      const bool kerb = R > G + 70 && R > B + 70;
                      return grey || kerb;
                  }, l, r);
              },
              [&](int y) { return line_inv_[y]; }, fb_);
}

std::string Sega32::stereo_debug() const
{
    char b[96];
    std::snprintf(b, sizeof b, "road active=%d horizon %.1f mirror %d", road_active_ ? 1 : 0, double(horizon_), mirror_bottom_);
    return b;
}

Feedback Sega32::feedback() const
{
    Feedback f = fb_;
    if (road_active_) {
        // speed word in work RAM (F1 Exhaust Note: 0x20103a, km/h)
        const S32GameDef& d = game_def(title_);
        const auto& ram = board_[0]->ram();
        if (d.speed_addr) f.speed_kmh = float(ram[d.speed_addr] | (ram[d.speed_addr + 1] << 8)) * d.speed_scale;
        f.top_kmh = d.top_kmh;
    }
    return f;
}

void Sega32::dump_sprites(FILE* f) const
{
    std::vector<sega::S32Video::SpriteInfo> list;
    board_[0]->video.list_sprites(list);
    for (const auto& s : list)
        std::fprintf(f, "  spr %4d g%d clip %d,%d-%d,%d x %4d y %4d w %4d h %4d %04x %04x %04x %04x %04x %04x %04x %04x%s\n", s.list_index,
                     s.group, s.clip.min_x, s.clip.min_y, s.clip.max_x, s.clip.max_y, s.x, s.y, s.w, s.h,
                     s.data[0], s.data[1], s.data[2], s.data[3], s.data[4], s.data[5], s.data[6], s.data[7], s.shadow ? " shadow" : "");
}

void Sega32::dump_road(FILE* f) const
{
    const sega::S32Video& v = board_[0]->video;
    const uint16_t* vr = v.latched_vram();
    std::fprintf(f, "main pc %06x  sub pc %06x  enabled layers %02x display %d width %d\n", board_[0]->cpu->pc(), boards_ > 1 ? board_[1]->cpu->pc() : 0,
                 v.enabled_layers(), v.display_enabled() ? 1 : 0, v.screen_width());
    std::fprintf(f, "%s\n", stereo_debug().c_str());
    std::fprintf(f, "ctl:");
    for (int i = 0; i < 0x50; ++i) std::fprintf(f, "%s%04x", (i % 16) ? " " : "\n  ", vr[0x1ff00 / 2 + i]);
    std::fprintf(f, "\nmixer:");
    for (int i = 0; i < 0x40; ++i) std::fprintf(f, "%s%04x", (i % 16) ? " " : "\n  ", v.latched_mixer()[i]);
    std::fprintf(f, "\n");
}

void Sega32::render(const RenderOptions& opt, Image& out)
{
    const int s = std::clamp(opt.scale, 1, 16);
    const int W = info_.native_width * s, H = VIS_LINES * s;
    out.resize(W, H);
    const sega::S32Video& v = board_[0]->video;
    const stereo::Eye e = road_active_ ? opt.eye : stereo::Eye{};
    // shifts at native resolution
    auto shift_of = [&](float inv) { return e.shift_px(inv, 1); };
    const int hud = shift_of(e.inv_hud);
    const int far_ = shift_of(stereo::INV_FAR), near_bg = shift_of(stereo::INV_NEAR_BG);
    const int cockpit = shift_of(1.1f);
    const char* roles = game_def(title_).roles;
    int line_shift[VIS_LINES];
    for (int y = 0; y < VIS_LINES; ++y) line_shift[y] = line_inv_[y] > 0.0f ? shift_of(line_inv_[y]) : near_bg;
    std::vector<uint16_t> spr;
    v.draw_sprites(
        [&](const uint16_t* d) -> int {
            if (e.mono()) return 0;
            const auto it = sprite_inv_.find(d);
            if (it == sprite_inv_.end()) return 0;
            if (it->second == -1.0f) return sega::S32Video::PER_LINE;
            if (it->second == -2.0f) return hud;
            return shift_of(it->second);
        },
        line_shift, spr);
    std::vector<uint32_t> native(size_t(sega::S32Video::W) * VIS_LINES, 0xff000000u);
    v.mix(native.data(), sega::S32Video::W,
          [&](int layer, int y) -> int {
              if (e.mono()) return 0;
              if (y <= mirror_bottom_) return hud;
              switch (roles[std::clamp(layer, 0, 5)]) {
                  case 'G': return line_inv_[y] > 0.0f ? line_shift[y] : near_bg; // grass plane (hills above it)
                  case 'S': return line_inv_[y] > 0.0f ? line_shift[y] : far_;    // ground fill below, sky above
                  case 'F': return far_;                                         // sky
                  case 'N': return near_bg;                                      // hills, skyline
                  case 'C': return cockpit;                                      // bonnet, dashboard
                  default: return hud;                                           // text, HUD
              }
          },
          spr);
    uint32_t* px = out.px.data();
    for (int Y = 0; Y < H; ++Y) {
        const uint32_t* src = native.data() + size_t(Y / s) * sega::S32Video::W;
        uint32_t* dst = px + size_t(Y) * W;
        for (int X = 0; X < W; ++X) dst[X] = src[X / s];
    }
}

} // namespace vp
