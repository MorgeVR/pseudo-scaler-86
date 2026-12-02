#include <vector>
#include <string>
#include <memory>
#include <cstdint>
#include "games/taitoz_ext.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>

#include "core/log.h"
#include "core/state.h"
#include "video/road_feel.h"

namespace vp {

using taitoz::Mem16;
using L = LoadType;

// ---------------------------------------------------------------------------
// ROM sets (MAME 0.139u1 names and CRCs; matching is by CRC, so other
// releases of the same dumps work too)
// ---------------------------------------------------------------------------
static std::vector<RegionSpec> sci_regions()
{
    return {
        {"maincpu", 0x80000, {
            {"c09-37.43", 0x0fecea17, 0x20000, 0x00000, L::Even16},
            {"c09-38.40", 0xe46ebd9b, 0x20000, 0x00001, L::Even16},
            {"c09-42.38", 0xf4404f87, 0x20000, 0x40000, L::Even16},
            {"c09-39.41", 0xde87bcb9, 0x20000, 0x40001, L::Even16}}},
        {"sub", 0x20000, {
            {"c09-33.6", 0xcf4e6c5b, 0x10000, 0x00000, L::Even16},
            {"c09-32.5", 0xa4713719, 0x10000, 0x00001, L::Even16}}},
        {"audiocpu", 0x2c000, {
            {"c09-34.31", 0xa21b3151, 0x04000, 0x00000, L::Bytes},
            {"c09-34.31", 0xa21b3151, 0x1c000, 0x10000, L::Continue, 0x4000}}},
        {"gfx1", 0x80000, {{"c09-05.16", 0x890b38f0, 0x80000, 0, L::Bytes}}},
        {"gfx2", 0x200000, {
            {"c09-04.52", 0x2cbb3c9b, 0x80000, 0, L::Byte32},
            {"c09-02.53", 0xa83a0389, 0x80000, 1, L::Byte32},
            {"c09-03.54", 0xa31d0e80, 0x80000, 2, L::Byte32},
            {"c09-01.55", 0x64bfea10, 0x80000, 3, L::Byte32}}},
        {"gfx3", 0x80000, {{"c09-07.15", 0x963bc82b, 0x80000, 0, L::Bytes}}},
        {"user1", 0x80000, {{"c09-06.37", 0x12df6d7b, 0x80000, 0, L::Bytes}}},
        {"ymsnd", 0x180000, {
            {"c09-14.42", 0xad78bf46, 0x80000, 0x000000, L::Bytes},
            {"c09-13.43", 0xd57c41d3, 0x80000, 0x080000, L::Bytes},
            {"c09-12.44", 0x56c99fa5, 0x80000, 0x100000, L::Bytes}}},
        {"ymsnd.deltat", 0x80000, {{"c09-15.29", 0xe63b9095, 0x80000, 0, L::Bytes}}},
    };
}

static std::vector<RegionSpec> enforce_regions()
{
    return {
        {"maincpu", 0x40000, {
            {"b58-27.27", 0xa1aa0191, 0x20000, 0x00000, L::Even16},
            {"b58-19.19", 0x40f43da3, 0x20000, 0x00001, L::Even16}}},
        {"sub", 0x40000, {
            {"b58-26.26", 0xe823c85c, 0x20000, 0x00000, L::Even16},
            {"b58-18.18", 0x65328a3e, 0x20000, 0x00001, L::Even16}}},
        {"audiocpu", 0x1c000, {
            {"b58-32.41", 0xf3fd8eca, 0x04000, 0x00000, L::Bytes},
            {"b58-32.41", 0xf3fd8eca, 0x0c000, 0x10000, L::Continue, 0x4000}}},
        {"gfx1", 0x80000, {{"b58-09.13", 0x9ffd5b31, 0x80000, 0, L::Bytes}}},
        {"gfx2", 0x200000, {
            {"b58-04.7", 0x9482f08d, 0x80000, 0, L::Byte32},
            {"b58-03.6", 0x158bc440, 0x80000, 1, L::Byte32},
            {"b58-02.2", 0x6a6e307c, 0x80000, 2, L::Byte32},
            {"b58-01.1", 0x01e9f0a8, 0x80000, 3, L::Byte32}}},
        {"gfx3", 0x80000, {{"b58-06.116", 0xb3495d70, 0x80000, 0, L::Bytes}}},
        {"user1", 0x80000, {{"b58-05.71", 0xd1f4991b, 0x80000, 0, L::Bytes}}},
        {"ymsnd", 0x100000, {
            {"b58-07.11", 0xeeb5ba08, 0x80000, 0x00000, L::Bytes},
            {"b58-08.12", 0x049243cf, 0x80000, 0x80000, L::Bytes}}},
        {"ymsnd.deltat", 0x80000, {{"b58-10.14", 0xedce0cc1, 0x80000, 0, L::Bytes}}},
    };
}

static std::vector<RegionSpec> aquajack_regions()
{
    return {
        {"maincpu", 0x40000, {
            {"b77-22.rom", 0x67400dde, 0x20000, 0x00000, L::Even16},
            {"34.17", 0xcd4d0969, 0x20000, 0x00001, L::Even16}}},
        {"sub", 0x40000, {
            {"b77-24.rom", 0x95e643ed, 0x20000, 0x00000, L::Even16},
            {"b77-23.rom", 0x395a7d1c, 0x20000, 0x00001, L::Even16}}},
        {"audiocpu", 0x1c000, {
            {"b77-20.rom", 0x84ba54b7, 0x04000, 0x00000, L::Bytes},
            {"b77-20.rom", 0x84ba54b7, 0x0c000, 0x10000, L::Continue, 0x4000}}},
        {"gfx1", 0x80000, {{"b77-05.rom", 0x7238f0ff, 0x80000, 0, L::Bytes}}},
        {"gfx2", 0x200000, {
            {"b77-04.rom", 0xbed0be6c, 0x80000, 0, L::Byte32},
            {"b77-03.rom", 0x9a3030a7, 0x80000, 1, L::Byte32},
            {"b77-02.rom", 0xdaea0d2e, 0x80000, 2, L::Byte32},
            {"b77-01.rom", 0xcdab000d, 0x80000, 3, L::Byte32}}},
        {"gfx3", 0x80000, {{"b77-07.rom", 0x7db1fc5e, 0x80000, 0, L::Bytes}}},
        {"user1", 0x80000, {{"b77-06.rom", 0xce2aed00, 0x80000, 0, L::Bytes}}},
        {"ymsnd", 0x80000, {{"b77-09.rom", 0x948e5ad9, 0x80000, 0, L::Bytes}}},
        {"ymsnd.deltat", 0x80000, {{"b77-08.rom", 0x119b9485, 0x80000, 0, L::Bytes}}},
    };
}

static std::vector<RegionSpec> dblaxle_regions()
{
    return {
        {"maincpu", 0x80000, {
            {"c78-41-1.2", 0xcf297fe4, 0x20000, 0x00000, L::Even16},
            {"c78-43-1.4", 0x38a8bad6, 0x20000, 0x00001, L::Even16},
            {"c78-42-1.3", 0x4124ab2b, 0x20000, 0x40000, L::Even16},
            {"c78-44-1.5", 0x50a55b6e, 0x20000, 0x40001, L::Even16}}},
        {"sub", 0x40000, {
            {"c78-30-1.35", 0x026aac18, 0x20000, 0x00000, L::Even16},
            {"c78-31-1.36", 0x67ce23e8, 0x20000, 0x00001, L::Even16}}},
        {"audiocpu", 0x2c000, {
            {"c78-34.c42", 0xf2186943, 0x04000, 0x00000, L::Bytes},
            {"c78-34.c42", 0xf2186943, 0x1c000, 0x10000, L::Continue, 0x4000}}},
        {"gfx1", 0x100000, {
            {"c78-10.12", 0x44b1897c, 0x80000, 0x00000, L::Even16},
            {"c78-11.11", 0x7db3d4a3, 0x80000, 0x00001, L::Even16}}},
        {"gfx2", 0x400000, {
            {"c78-08.25", 0x6c725211, 0x100000, 0, L::Byte32},
            {"c78-07.33", 0x9da00d5b, 0x100000, 1, L::Byte32},
            {"c78-06.23", 0x8309e91b, 0x100000, 2, L::Byte32},
            {"c78-05.31", 0x90001f68, 0x100000, 3, L::Byte32}}},
        {"gfx3", 0x80000, {{"c78-09.12", 0x0dbde6f5, 0x80000, 0, L::Bytes}}},
        {"user1", 0x80000, {{"c78-04.3", 0xcc1aa37c, 0x80000, 0, L::Bytes}}},
        {"ymsnd", 0x180000, {
            {"c78-12.33", 0xb0267404, 0x100000, 0x000000, L::Bytes},
            {"c78-13.46", 0x1b363aa2, 0x080000, 0x100000, L::Bytes}}},
        {"ymsnd.deltat", 0x80000, {{"c78-14.31", 0x9cad4dfb, 0x80000, 0, L::Bytes}}},
    };
}

static std::vector<RegionSpec> racingb_regions()
{
    return {
        {"maincpu", 0x80000, {
            {"c84-110.3", 0x119a8d3b, 0x20000, 0x00000, L::Even16},
            {"c84-111.5", 0x1f095692, 0x20000, 0x00001, L::Even16},
            {"c84-104.2", 0x37077fc6, 0x20000, 0x40000, L::Even16},
            {"c84-103.4", 0x4ca1d1c2, 0x20000, 0x40001, L::Even16}}},
        {"sub", 0x40000, {
            {"c84-99.35", 0x24778f40, 0x20000, 0x00000, L::Even16},
            {"c84-100.36", 0x2b99258a, 0x20000, 0x00001, L::Even16}}},
        {"audiocpu", 0x2c000, {
            {"c84-101.42", 0x9322106e, 0x04000, 0x00000, L::Bytes},
            {"c84-101.42", 0x9322106e, 0x1c000, 0x10000, L::Continue, 0x4000}}},
        {"gfx1", 0x100000, {
            {"c84-90.12", 0x83ee0e8d, 0x80000, 0x00000, L::Even16},
            {"c84-89.11", 0xaae43c87, 0x80000, 0x00001, L::Even16}}},
        {"gfx2", 0x400000, {
            {"c84-92.25", 0x56e8fd55, 0x100000, 0, L::Byte32},
            {"c84-94.33", 0x6117c19b, 0x100000, 1, L::Byte32},
            {"c84-91.23", 0xb1b0146c, 0x100000, 2, L::Byte32},
            {"c84-93.31", 0x8837bb4e, 0x100000, 3, L::Byte32}}},
        {"gfx3", 0x80000, {{"c84-84.12", 0x34dc486b, 0x80000, 0, L::Bytes}}},
        {"user1", 0x80000, {{"c84-88.3", 0xedd1f49c, 0x80000, 0, L::Bytes}}},
        {"ymsnd", 0x180000, {
            {"c84-86.33", 0x98d9771e, 0x100000, 0x000000, L::Bytes},
            {"c84-87.46", 0x9c1dd80c, 0x080000, 0x100000, L::Bytes}}},
        {"ymsnd.deltat", 0x80000, {{"c84-85.31", 0x24cd838d, 0x80000, 0, L::Bytes}}},
    };
}

static const GfxLayout tile16x8_layout = {
    16, 8, 4,
    {0, 8, 16, 24},
    {32, 33, 34, 35, 36, 37, 38, 39, 0, 1, 2, 3, 4, 5, 6, 7},
    {0 * 64, 1 * 64, 2 * 64, 3 * 64, 4 * 64, 5 * 64, 6 * 64, 7 * 64},
    64 * 8};

static const GfxLayout charlayout = {
    8, 8, 4,
    {0, 1, 2, 3},
    {2 * 4, 3 * 4, 0 * 4, 1 * 4, 6 * 4, 7 * 4, 4 * 4, 5 * 4},
    {0 * 32, 1 * 32, 2 * 32, 3 * 32, 4 * 32, 5 * 32, 6 * 32, 7 * 32},
    32 * 8};

// TC0480SCP background tiles (MAME 0.139 dblaxle_charlayout)
static const GfxLayout scp_tilelayout = {
    16, 16, 4,
    {0, 1, 2, 3},
    {1 * 4, 0 * 4, 5 * 4, 4 * 4, 3 * 4, 2 * 4, 7 * 4, 6 * 4, 9 * 4, 8 * 4, 13 * 4, 12 * 4, 11 * 4, 10 * 4, 15 * 4, 14 * 4},
    {0 * 64, 1 * 64, 2 * 64, 3 * 64, 4 * 64, 5 * 64, 6 * 64, 7 * 64,
     8 * 64, 9 * 64, 10 * 64, 11 * 64, 12 * 64, 13 * 64, 14 * 64, 15 * 64},
    128 * 8};

static constexpr int SCREEN_W = 320, FPS = 60;

// ---------------------------------------------------------------------------
// Bus: a small table of address ranges per CPU
// ---------------------------------------------------------------------------
struct TaitoZExt::Bus68 : Bus {
    TaitoZExt& m;
    const std::vector<MapEntry>& map;
    const std::vector<uint8_t>& rom;
    Bus68(TaitoZExt& g, const std::vector<MapEntry>& mp, const std::vector<uint8_t>& r) : m(g), map(mp), rom(r) {}

    const MapEntry* find(uint32_t a) const
    {
        for (const auto& e : map) if (a >= e.lo && a <= e.hi) return &e;
        return nullptr;
    }
    uint16_t read16(uint32_t a) override
    {
        a &= 0xfffffe;
        if (a < rom.size()) return uint16_t((rom[a] << 8) | rom[a + 1]);
        const MapEntry* e = find(a);
        if (!e) return 0;
        const uint32_t off = a - e->lo;
        switch (e->dev) {
            case Dev::Rom: return 0;
            case Dev::Mem: case Dev::PalRam: return e->mem->r16(off % uint32_t(e->mem->size()));
            case Dev::Pcr: return (off & 6) == 2 ? m.pcr_.read_data() : 0xff;
            case Dev::ScnCtrl: return m.scn_.ctrl_r16(off);
            case Dev::ScpCtrl: return m.scp_.ctrl_r16(off);
            case Dev::SprFrame: return uint16_t(m.spriteframe_ << 8);
            case Dev::Ioc220: return m.ioc_read(int(off >> 1));
            case Dev::Nio: return m.ioc_read(int((off >> 1) ^ 1));
            case Dev::Ioc040: return (off >> 1) == 0 ? m.ioc_.read_port_data() : m.ioc_.port;
            case Dev::Steer: return m.steer_r(int(off >> 1));
            case Dev::Sound: return off == 2 ? m.syt_.master_comm_r() : 0;
            case Dev::ReadFF: return 0xff;
            default: return 0;
        }
    }
    uint8_t read8(uint32_t a) override
    {
        const uint16_t w = read16(a & ~1u);
        return (a & 1) ? uint8_t(w) : uint8_t(w >> 8);
    }
    uint16_t fetch16(uint32_t a) override
    {
        if (a < rom.size()) return uint16_t((rom[a] << 8) | rom[a + 1]);
        return read16(a);
    }
    void write16(uint32_t a, uint16_t v) override
    {
        a &= 0xfffffe;
        const MapEntry* e = find(a);
        if (!e) return;
        const uint32_t off = a - e->lo;
        switch (e->dev) {
            case Dev::Mem: e->mem->w16(off % uint32_t(e->mem->size()), v); break;
            case Dev::PalRam: e->mem->w16(off, v); m.pal_w(off); break;
            case Dev::Pcr: if (off == 0) m.pcr_.write_addr(v); else if (off == 2) m.pcr_.write_data(v); break;
            case Dev::ScnCtrl: m.scn_.ctrl_w16(off, v); break;
            case Dev::ScpCtrl: m.scp_.ctrl_w16(off, v); break;
            case Dev::SprFrame: m.spriteframe_ = uint8_t(v >> 8); break;
            case Dev::Ioc220: m.ioc_.regs[(off >> 1) & 7] = uint8_t(v); break;
            case Dev::Nio: m.ioc_.regs[((off >> 1) ^ 1) & 7] = uint8_t(v); break;
            case Dev::Ioc040: if ((off >> 1) == 0) m.ioc_.write_port_data(uint8_t(v)); else m.ioc_.port = uint8_t(v); break;
            case Dev::Sound: if (off == 0) m.syt_.master_port_w(uint8_t(v)); else if (off == 2) m.syt_.master_comm_w(uint8_t(v)); break;
            case Dev::CpuCtrl: m.cpua_ctrl_w(uint8_t(v)); break;
            case Dev::OutW: m.out_w(uint8_t(v)); break;
            default: break;
        }
    }
    void write8(uint32_t a, uint8_t v) override
    {
        const MapEntry* e = find(a & 0xffffff);
        if (!e) return;
        const uint32_t off = (a & 0xffffff) - e->lo;
        const bool lo = (a & 1) != 0;
        switch (e->dev) {
            case Dev::Mem: e->mem->w8(off % uint32_t(e->mem->size()), v); break;
            case Dev::PalRam: e->mem->w8(off, v); m.pal_w(off & ~1u); break;
            case Dev::Pcr: if ((off & ~1u) == 0) m.pcr_.write_addr(v); else if ((off & ~1u) == 2) m.pcr_.write_data(v); break;
            case Dev::ScnCtrl: m.scn_.ctrl_w8(off, v); break;
            case Dev::ScpCtrl: m.scp_.ctrl_w8(off, v); break;
            case Dev::SprFrame: if (!lo) m.spriteframe_ = v; break;
            case Dev::Ioc220: if (lo) m.ioc_.regs[(off >> 1) & 7] = v; break;
            case Dev::Nio: m.ioc_.regs[((off >> 1) ^ 1) & 7] = v; break;
            case Dev::Ioc040: if (lo) { if ((off >> 1) == 0) m.ioc_.write_port_data(v); else m.ioc_.port = v; } break;
            case Dev::Sound: if (lo) { if ((off & ~1u) == 0) m.syt_.master_port_w(v); else if ((off & ~1u) == 2) m.syt_.master_comm_w(v); } break;
            case Dev::CpuCtrl: m.cpua_ctrl_w(v); break;
            case Dev::OutW: if (lo) m.out_w(v); break;
            default: break;
        }
    }
};

// ---------------------------------------------------------------------------

TaitoZExt::TaitoZExt(TZGame g) : g_(g)
{
    info_.maker = "Taito";
    info_.native_width = SCREEN_W;
    info_.refresh = FPS;
    switch (g_) {
        case TZGame::SCI:
            info_.id = "sci"; info_.title = "Special Criminal Investigation (World)"; info_.year = "1989";
            cpu_clock_ = 16000000; spr_format_ = 2; spr_y_offs_ = 6; int6_alternate_ = true;
            car_row_ = 358.0f; // road row under the player's tyres (line 232)
            break;
        case TZGame::Enforce:
            info_.id = "enforce"; info_.title = "Enforce (Japan)"; info_.year = "1988";
            cpu_clock_ = 12000000; spr_format_ = 0; spr_y_offs_ = 5; full_zoom_ = 0x7f;
            screen_h_ = 224; first_row_ = 24; irq6_frame_ = true;
            car_row_ = 225.0f; // from walkers on the ground: zoom vs. road row at their feet
            info_.controls = ControlStyle::Flight;
            break;
        case TZGame::AquaJack:
            info_.id = "aquajack"; info_.title = "Aqua Jack (World)"; info_.year = "1990";
            cpu_clock_ = 12000000; spr_format_ = 3; spr_y_offs_ = 3;
            // Objects on the water stand (zoom + 1) lines below the horizon;
            // the player's craft (zoom 0x3f, drawn lower) meets the water
            // about 101 lines below it: that is the screen plane.
            depth_mode_ = DepthMode::SpritePlane; full_zoom_ = 100;
            slices_ = 1000; // MAME: hangs without heavy CPU interleave (shared RAM flag at ($6002,A5))
            info_.controls = ControlStyle::Flight;
            break;
        case TZGame::DblAxle:
            info_.id = "dblaxle"; info_.title = "Double Axle (US)"; info_.year = "1991"; info_.maker = "Taito America";
            cpu_clock_ = 16000000; spr_format_ = 1; spr_y_offs_ = 7; use_scp_ = true; steer_span_ = 0x40;
            car_row_ = 286.0f; hud_full_zoom_ = true; // truck wheels: zoom 0x38 on road row ~255
            break;
        case TZGame::RacingB:
            info_.id = "racingb"; info_.title = "Racing Beat (World)"; info_.year = "1991";
            cpu_clock_ = 16000000; spr_format_ = 2; spr_y_offs_ = 7; use_scp_ = true; int6_alternate_ = true;
            steer_span_ = 0x60;
            // the road is TC0480SCP layers with row zoom; TC0150ROD only draws
            // the rear-view mirror. The player's car is built at zoom ~0x29.
            depth_mode_ = DepthMode::ScpRowZoom; full_zoom_ = 41; hud_full_zoom_ = true; hud_rows_ = 50;
            break;
    }
    info_.native_height = screen_h_;
}

TaitoZExt::~TaitoZExt() = default;

void TaitoZExt::setup_maps()
{
    auto M = [](uint32_t lo, uint32_t hi, Dev d, Mem16* mem = nullptr) { return MapEntry{lo, hi, d, mem}; };
    switch (g_) {
        case TZGame::SCI:
            map_a_ = {M(0x100000, 0x107fff, Dev::Mem, &ram_a_), M(0x108000, 0x10bfff, Dev::Mem, &shared_),
                      M(0x10c000, 0x10ffff, Dev::Mem, &ram_a2_), M(0xc00000, 0xc03fff, Dev::Mem, &spriteram_),
                      M(0xa00000, 0xa0ffff, Dev::Mem, &scn_.ram), M(0xa20000, 0xa2000f, Dev::ScnCtrl),
                      M(0x800000, 0x801fff, Dev::PalRam, &palram_), M(0x200000, 0x20000f, Dev::Ioc220),
                      M(0x200010, 0x20001f, Dev::Steer), M(0x400000, 0x400001, Dev::CpuCtrl),
                      M(0x420000, 0x420003, Dev::Sound), M(0xc08000, 0xc08001, Dev::SprFrame)};
            map_b_ = {M(0x200000, 0x203fff, Dev::Mem, &ram_b_), M(0x208000, 0x20bfff, Dev::Mem, &shared_),
                      M(0xa00000, 0xa01fff, Dev::Mem, &rod_.ram)};
            break;
        case TZGame::Enforce:
            map_a_ = {M(0x100000, 0x103fff, Dev::Mem, &ram_a_), M(0x104000, 0x107fff, Dev::Mem, &shared_),
                      M(0x300000, 0x3006ff, Dev::Mem, &spriteram_), M(0x400000, 0x401fff, Dev::Mem, &rod_.ram),
                      M(0x600000, 0x60ffff, Dev::Mem, &scn_.ram), M(0x620000, 0x62000f, Dev::ScnCtrl),
                      M(0x500000, 0x500007, Dev::Pcr), M(0x200000, 0x200001, Dev::OutW)};
            map_b_ = {M(0x100000, 0x103fff, Dev::Mem, &ram_b_), M(0x104000, 0x107fff, Dev::Mem, &shared_),
                      M(0x200000, 0x200003, Dev::Sound), M(0x300000, 0x300003, Dev::Ioc040)};
            break;
        case TZGame::AquaJack:
            map_a_ = {M(0x100000, 0x103fff, Dev::Mem, &ram_a_), M(0x104000, 0x107fff, Dev::Mem, &shared_),
                      M(0xc40000, 0xc403ff, Dev::Mem, &spriteram_), M(0x800000, 0x801fff, Dev::Mem, &rod_.ram),
                      M(0xa00000, 0xa0ffff, Dev::Mem, &scn_.ram), M(0xa20000, 0xa2000f, Dev::ScnCtrl),
                      M(0x300000, 0x300007, Dev::Pcr), M(0x200000, 0x200001, Dev::CpuCtrl)};
            map_b_ = {M(0x100000, 0x103fff, Dev::Mem, &ram_b_), M(0x104000, 0x107fff, Dev::Mem, &shared_),
                      M(0x200000, 0x20000f, Dev::Ioc220), M(0x300000, 0x300003, Dev::Sound),
                      M(0x800800, 0x80083f, Dev::ReadFF)};
            break;
        case TZGame::DblAxle:
            map_a_ = {M(0x200000, 0x203fff, Dev::Mem, &ram_a_), M(0x210000, 0x21ffff, Dev::Mem, &shared_),
                      M(0xc00000, 0xc03fff, Dev::Mem, &spriteram_), M(0xa00000, 0xa0ffff, Dev::Mem, &scp_.ram),
                      M(0x900000, 0x90ffff, Dev::Mem, &scp_.ram), M(0xa30000, 0xa3002f, Dev::ScpCtrl),
                      M(0x800000, 0x801fff, Dev::PalRam, &palram_), M(0x400000, 0x40000f, Dev::Nio),
                      M(0x400010, 0x40001f, Dev::Steer), M(0x600000, 0x600001, Dev::CpuCtrl),
                      M(0x620000, 0x620003, Dev::Sound)};
            map_b_ = {M(0x100000, 0x103fff, Dev::Mem, &ram_b_), M(0x110000, 0x11ffff, Dev::Mem, &shared_),
                      M(0x300000, 0x301fff, Dev::Mem, &rod_.ram), M(0x500000, 0x503fff, Dev::Mem, &ram_b2_)};
            break;
        case TZGame::RacingB:
            map_a_ = {M(0x100000, 0x103fff, Dev::Mem, &ram_a_), M(0x110000, 0x11ffff, Dev::Mem, &shared_),
                      M(0xb00000, 0xb03fff, Dev::Mem, &spriteram_), M(0x900000, 0x90ffff, Dev::Mem, &scp_.ram),
                      M(0x930000, 0x93002f, Dev::ScpCtrl), M(0x700000, 0x701fff, Dev::PalRam, &palram_),
                      M(0x300000, 0x30000f, Dev::Nio), M(0x300010, 0x30001f, Dev::Steer),
                      M(0x500002, 0x500003, Dev::CpuCtrl), M(0x520000, 0x520003, Dev::Sound),
                      M(0xb08000, 0xb08001, Dev::SprFrame)};
            map_b_ = {M(0x400000, 0x403fff, Dev::Mem, &ram_b_), M(0x410000, 0x41ffff, Dev::Mem, &shared_),
                      M(0xa00000, 0xa01fff, Dev::Mem, &rod_.ram), M(0xd00000, 0xd03fff, Dev::Mem, &ram_b2_)};
            break;
    }
}

bool TaitoZExt::load(const std::string& rom_path, std::string& err)
{
    if (!roms_.open(rom_path, err)) return false;
    std::vector<RegionSpec> regions;
    switch (g_) {
        case TZGame::SCI: regions = sci_regions(); break;
        case TZGame::Enforce: regions = enforce_regions(); break;
        case TZGame::AquaJack: regions = aquajack_regions(); break;
        case TZGame::DblAxle: regions = dblaxle_regions(); break;
        case TZGame::RacingB: regions = racingb_regions(); break;
    }
    if (!roms_.build(regions, err)) return false;

    rom_a_ = roms_.region("maincpu");
    rom_b_ = roms_.region("sub");
    road_rom_ = roms_.region("gfx3");
    spritemap_ = roms_.region("user1");
    const auto& g1 = roms_.region("gfx1");
    const auto& g2 = roms_.region("gfx2");
    gfx_scr_ = decode_gfx(use_scp_ ? scp_tilelayout : charlayout, g1.data(), g1.size());
    gfx_obj_ = decode_gfx(tile16x8_layout, g2.data(), g2.size());
    VP_INFO("%s: decoded %d background tiles, %d sprite tiles", info_.id.c_str(), gfx_scr_.count, gfx_obj_.count);

    scn_.set_gfx(&gfx_scr_);
    scp_.set_gfx(&gfx_scr_);
    rod_.set_gfx(&road_rom_);
    pcr_.rbswap = (g_ == TZGame::Enforce); // MAME: xRGB_555 (AquaJack xBGR_555)

    setup_maps();
    bus_a_ = std::make_unique<Bus68>(*this, map_a_, rom_a_);
    bus_b_ = std::make_unique<Bus68>(*this, map_b_, rom_b_);
    cpu_a_ = std::make_unique<M68000>(*bus_a_, "maincpu");
    cpu_b_ = std::make_unique<M68000>(*bus_b_, "sub");
    sound_.attach(&roms_.region("audiocpu"), &roms_.region("ymsnd"), &roms_.region("ymsnd.deltat"), &syt_);
    // MAME route gains for the YM2610's FM / ADPCM outputs (Chase H.Q. = 1.0)
    switch (g_) {
        case TZGame::SCI: case TZGame::AquaJack: sound_.fm_gain = 2.0f; break;
        case TZGame::Enforce: sound_.fm_gain = 20.0f; break;
        case TZGame::DblAxle: case TZGame::RacingB: sound_.fm_gain = 8.0f; break;
    }

    road_params_ = taitoz::RoadParams{};
    if (g_ == TZGame::Enforce) {
        road_params_.y_offs = -3; road_params_.type = 1; road_params_.road_trans = false;
    } else if (g_ == TZGame::AquaJack) {
        road_params_.y_offs = -1; road_params_.palette_offs = 0; road_params_.type = 2; road_params_.road_trans = true;
    }

    reset();
    return true;
}

void TaitoZExt::reset()
{
    for (Mem16* m : {&ram_a_, &ram_a2_, &shared_, &ram_b_, &ram_b2_, &spriteram_, &palram_}) m->clear();
    pal_rgb_.fill(0xff000000u);
    scn_.reset(); scp_.reset(); rod_.reset(); pcr_.reset(); syt_.reset();
    sound_.reset();
    ioc_ = taitoz::TaitoIOC{};
    cpua_ctrl_ = 0xff;
    out_ = 0;
    spriteframe_ = 0;
    int6_toggle_ = false;
    int6_countdown_ = -1;
    cpu_a_->reset();
    cpu_b_->reset();
    cpu_b_->set_halted(false);
}

void TaitoZExt::pal_w(uint32_t off)
{
    const size_t i = (off >> 1) & 0xfff;
    pal_rgb_[i] = taitoz::TC0110PCR::to_rgba(palram_.w(i));
}

void TaitoZExt::cpua_ctrl_w(uint16_t v)
{
    cpua_ctrl_ = v & 0xff;
    const bool hold = !(cpua_ctrl_ & 1); // bit 0 releases CPU B from reset
    if (cpu_b_->halted() && !hold) cpu_b_->reset();
    cpu_b_->set_halted(hold);
    if (cpu_a_.get() == M68000::active()) cpu_a_->end_timeslice();
}

void TaitoZExt::out_w(uint8_t v)
{
    // Enforce (MAME contcirc_out_w): bit 0 sound CPU reset, bits 4/5 3D
    // glasses shutters, bits 6/7 road palette bank
    out_ = v;
    sound_.set_reset_line(!(v & 1));
}

uint8_t TaitoZExt::ioc_read(int port) const
{
    switch (port) {
        case 0: case 1: case 2: case 3: case 7: return ioc_.port_in[size_t(port)];
        case 4: return ioc_.regs[4];
        default: return 0xff;
    }
}

uint16_t TaitoZExt::steer_r(int offset) const
{
    const uint16_t s = uint16_t(steer_);
    if (g_ == TZGame::SCI) {
        if (offset == 4) return s & 0xff;
        if (offset == 5) return s >> 8;
        return 0xff;
    }
    // Double Axle / Racing Beat: high byte first
    if (offset == 4) return s >> 8;
    if (offset == 5) return s & 0xff;
    return 0;
}

void TaitoZExt::apply_inputs(const Inputs& in)
{
    auto& p = ioc_.port_in;
    const float sx = std::clamp(in.steer, -1.0f, 1.0f);
    steer_ = int16_t(std::lround(sx * float(steer_span_)));
    p[7] = 0xff;
    switch (g_) {
        case TZGame::SCI: {
            uint8_t dswa = 0xfe;                  // upright, demo sounds, 1 coin 1 credit
            if (in.test) dswa &= ~0x04;
            p[0] = dswa;
            p[1] = 0xff;
            uint8_t in0 = 0xff;
            if (in.fire) in0 &= ~0x02;            // gun
            if (in.coin1) in0 &= ~0x04;
            if (in.coin2) in0 &= ~0x08;
            if (in.service) in0 &= ~0x10;
            if (in.brake > 0.5f) in0 &= ~0x20;
            p[2] = in0;
            uint8_t in1 = 0xff;
            if (in.turbo) in1 &= ~0x01;
            if (in.start1) in1 &= ~0x08;
            if (in.gear_high) in1 &= ~0x10;
            if (in.accel > 0.5f) in1 &= ~0x20;
            p[3] = in1;
            break;
        }
        case TZGame::DblAxle: case TZGame::RacingB: {
            uint8_t dswa = 0xff;
            if (in.test) dswa &= ~0x04;
            p[0] = dswa;
            p[1] = g_ == TZGame::DblAxle ? 0x7b : 0xff; // no reverse gear, no buy-in
            uint8_t in0 = 0xff;
            if (in.gear_high) in0 &= ~0x02;
            if (in.coin1) in0 &= ~0x04;
            if (in.coin2) in0 &= ~0x08;
            if (in.service) in0 &= ~0x10;
            if (in.brake > 0.5f) in0 &= ~0x20;
            p[2] = in0;
            uint8_t in1 = 0xff;
            if (in.turbo) in1 &= ~0x01;           // nitro / pit in
            if (in.start1) in1 &= ~0x08;
            if (in.accel > 0.5f) in1 &= ~0x20;
            p[3] = in1;
            break;
        }
        case TZGame::Enforce: {
            uint8_t dswa = 0xff;
            if (in.test) dswa &= ~0x04;
            p[0] = dswa;
            p[1] = 0xef;                          // normal scenery
            const float sy = std::clamp(in.stick_y, -1.0f, 1.0f);
            uint8_t in0 = 0xf3;                   // coins active high
            if (in.coin2) in0 |= 0x04;
            if (in.coin1) in0 |= 0x08;
            if (in.service) in0 &= ~0x10;
            if (sy < -0.4f) in0 &= ~0x20;
            if (sy > 0.4f) in0 &= ~0x40;
            if (sx < -0.4f) in0 &= ~0x80;
            p[2] = in0;
            uint8_t in1 = 0xff;
            if (in.fire2) in1 &= ~0x01;           // gatling gun
            if (in.fire) in1 &= ~0x02;            // laser
            if (in.start1) in1 &= ~0x08;
            if (sx > 0.4f) in1 &= ~0x80;
            p[3] = in1;
            break;
        }
        case TZGame::AquaJack: {
            uint8_t dswa = 0x7f;                  // upright, demo sounds, 1 coin 1 credit
            if (in.test) dswa &= ~0x20;
            p[0] = dswa;
            p[1] = 0xff;
            const float sy = std::clamp(in.stick_y, -1.0f, 1.0f);
            uint8_t in0 = 0xff;
            if (in.coin1) in0 &= ~0x04;
            if (in.coin2) in0 &= ~0x08;
            if (in.service) in0 &= ~0x10;
            p[2] = in0;
            uint8_t in1 = 0xff;
            if (sy < -0.4f) in1 &= ~0x01;
            if (sx < -0.4f) in1 &= ~0x02;
            if (sx > 0.4f) in1 &= ~0x04;
            if (sy > 0.4f) in1 &= ~0x08;
            if (in.turbo) in1 &= ~0x10;           // button 3
            if (in.fire2) in1 &= ~0x20;           // button 2
            if (in.fire) in1 &= ~0x40;            // button 1
            p[3] = in1;
            if (in.start1) p[2] &= ~0x02;         // start (BUTTON4 on IN0)
            break;
        }
    }
}

void TaitoZExt::run_frame(const Inputs& in)
{
    apply_inputs(in);
    const int frame_irq = irq6_frame_ ? 6 : 4;
    cpu_a_->assert_irq(frame_irq);
    if (!cpu_b_->halted()) cpu_b_->assert_irq(frame_irq);
    if (int6_alternate_) {
        // MAME sci_interrupt: an extra IRQ 6 every other frame, 200000 - 500
        // CPU A cycles after the frame interrupt
        int6_toggle_ = !int6_toggle_;
        if (int6_toggle_) int6_countdown_ = 200000 - 500;
    }
    const int per_frame = cpu_clock_ / FPS;
    const int z80_per_frame = taitoz::TaitoSound::Z80_CLOCK / FPS;
    int done = 0, zdone = 0;
    for (int s = 0; s < slices_; ++s) {
        const int target = int((int64_t(per_frame) * (s + 1)) / slices_);
        const int ztarget = int((int64_t(z80_per_frame) * (s + 1)) / slices_);
        const int n = target - done;
        cpu_a_->run(n);
        cpu_b_->run(n);
        sound_.run(ztarget - zdone);
        if (int6_countdown_ >= 0) {
            int6_countdown_ -= n;
            if (int6_countdown_ < 0) cpu_a_->assert_irq(6);
        }
        done = target;
        zdone = ztarget;
    }
}

// ---------------------------------------------------------------------------
// Save states
// ---------------------------------------------------------------------------
std::vector<uint8_t> TaitoZExt::save_state() const
{
    StateWriter w;
    w.tag("PS86-TAITOZX-1");
    w.put(uint8_t(g_));
    w.blob(cpu_a_->save());
    w.blob(cpu_b_->save());
    for (const Mem16* m : {&ram_a_, &ram_a2_, &shared_, &ram_b_, &ram_b2_, &spriteram_, &palram_, &scn_.ram, &rod_.ram}) w.blob(m->b);
    w.bytes(scn_.ctrl, sizeof scn_.ctrl);
    scp_.save(w);
    pcr_.save(w);
    ioc_.save(w);
    w.bytes(ioc_.port_in.data(), ioc_.port_in.size());
    syt_.save(w);
    w.put(cpua_ctrl_);
    w.put(out_);
    w.put(spriteframe_);
    w.put(int6_toggle_);
    w.put(int6_countdown_);
    w.blob(sound_.save());
    return w.data;
}

bool TaitoZExt::load_state(const std::vector<uint8_t>& data)
{
    StateReader r(data);
    r.expect("PS86-TAITOZX-1");
    uint8_t g = 0;
    r.get(g);
    if (!r.ok || g != uint8_t(g_)) return false;
    std::vector<uint8_t> a, b, snd;
    r.blob(a);
    r.blob(b);
    Mem16* dst[] = {&ram_a_, &ram_a2_, &shared_, &ram_b_, &ram_b2_, &spriteram_, &palram_, &scn_.ram, &rod_.ram};
    std::vector<std::vector<uint8_t>> mems(9);
    for (auto& m : mems) r.blob(m);
    if (!r.ok) return false;
    for (int i = 0; i < 9; ++i) if (mems[size_t(i)].size() != dst[i]->b.size()) return false;
    r.bytes(scn_.ctrl, sizeof scn_.ctrl);
    if (!scp_.load(r)) return false;
    pcr_.load(r);
    ioc_.load(r);
    r.bytes(ioc_.port_in.data(), ioc_.port_in.size());
    syt_.load(r);
    r.get(cpua_ctrl_);
    r.get(out_);
    r.get(spriteframe_);
    r.get(int6_toggle_);
    r.get(int6_countdown_);
    r.blob(snd);
    if (!r.ok || !cpu_a_->load(a) || !cpu_b_->load(b) || !sound_.load(snd)) return false;
    for (int i = 0; i < 9; ++i) dst[i]->b = mems[size_t(i)];
    for (uint32_t i = 0; i < 0x1000; ++i) pal_w(i * 2);
    return true;
}

// ---------------------------------------------------------------------------
// Sprites (MAME taito_z_v.cpp: contcirc / bshark / sci / aquajack _draw_sprites_16x8)
// ---------------------------------------------------------------------------
void TaitoZExt::list_sprites(std::vector<Sprite>& v) const
{
    v.clear();
    auto add = [&](int offs, int x, int y, int zx, int zy, int tile, int color, int fx, int fy, int pri) {
        if (!tile) return;
        v.push_back(Sprite{x, y, zx, zy, tile, color, fx, fy, pri, offs / 4});
    };
    switch (spr_format_) {
        case 0: // Continental Circus / Enforce: 0x700 bytes, front to back
            for (int offs = 0; offs < 0x700 / 2; offs += 4) {
                const uint16_t w0 = spriteram_.w(size_t(offs)), w1 = spriteram_.w(size_t(offs) + 1);
                const uint16_t w2 = spriteram_.w(size_t(offs) + 2), w3 = spriteram_.w(size_t(offs) + 3);
                add(offs, w2 & 0x1ff, w0 & 0x1ff, w3 & 0x7f, (w0 & 0xfe00) >> 9, w1 & 0x7ff, (w3 & 0xff00) >> 8,
                    (w2 & 0x4000) >> 14, (w2 & 0x2000) >> 13, (w2 & 0x8000) >> 15);
            }
            break;
        case 1: case 2: { // Battle Shark / Double Axle (whole RAM), S.C.I. / Racing Beat (alternate halves)
            int start = 0, end = int(spriteram_.size() / 2);
            if (spr_format_ == 2) { start = 0x800 - (spriteframe_ & 1) * 0x800; end = start + 0x800; }
            for (int offs = end - 4; offs >= start; offs -= 4) {
                const uint16_t w0 = spriteram_.w(size_t(offs)), w1 = spriteram_.w(size_t(offs) + 1);
                const uint16_t w2 = spriteram_.w(size_t(offs) + 2), w3 = spriteram_.w(size_t(offs) + 3);
                add(offs, w2 & 0x1ff, w0 & 0x1ff, w1 & 0x3f, (w0 & 0x7e00) >> 9, w3 & 0x1fff, (w1 & 0x7f80) >> 7,
                    (w2 & 0x4000) >> 14, (w2 & 0x8000) >> 15, (w1 & 0x8000) >> 15);
            }
            break;
        }
        case 3: // Aqua Jack: 0x400 bytes, front to back
            for (int offs = 0; offs < 0x400 / 2; offs += 4) {
                const uint16_t w0 = spriteram_.w(size_t(offs)), w1 = spriteram_.w(size_t(offs) + 1);
                const uint16_t w2 = spriteram_.w(size_t(offs) + 2), w3 = spriteram_.w(size_t(offs) + 3);
                add(offs, w1 & 0x1ff, w0 & 0x1ff, w2 & 0x3f, (w0 & 0x7e00) >> 9, w3 & 0x1fff, (w2 & 0xff00) >> 8,
                    (w1 & 0x4000) >> 14, (w3 & 0x8000) >> 15, (w1 & 0x8000) >> 15);
            }
            break;
    }
    // positions as drawn
    const int span = spr_format_ == 0 ? 128 : 64;
    for (auto& sp : v) {
        sp.zoomx += 1;
        sp.zoomy += 1;
        sp.y += spr_y_offs_;
        if (spr_format_ != 3) sp.y += span - sp.zoomy;
        if (sp.x > 0x140) sp.x -= 0x200;
        if (sp.y > 0x140) sp.y -= 0x200;
    }
}

void TaitoZExt::draw_sprites(Canvas& c, const stereo::Eye& eye) const
{
    static const uint32_t primasks[2] = {0xf0, 0xfc};
    auto map_word = [&](uint32_t i) -> uint16_t {
        const size_t b = (size_t(i) * 2) % spritemap_.size();
        return uint16_t(spritemap_[b] | (spritemap_[b + 1] << 8));
    };
    const int s = c.scale;
    const bool ground_rule_any = ground_rule_ && !eye.mono() && road_depth_.active();
    const int cols = spr_format_ == 0 ? 8 : 4, rows = spr_format_ == 0 ? 16 : 8;
    const int map_shift = spr_format_ == 0 ? 7 : 5;

    for (const Sprite& sp : frame_sprites_) {
        const bool hud = (hud_full_zoom_ && sp.zoomy == 0x40) || (sp.y + sp.zoomy - c.y0 < hud_rows_);
        const float inv = hud ? eye.inv_hud : float(sp.zoomy) / float(full_zoom_ + 1);
        const bool ground_rule = ground_rule_any && !hud;
        const int shift = eye.shift_px(inv, s);
        const uint32_t map_offset = uint32_t(sp.tile) << map_shift;
        const uint32_t pmask = primasks[sp.priority] | (1u << 31);
        for (int chunk = 0; chunk < cols * rows; ++chunk) {
            const int k = chunk % cols, j = chunk / cols;
            const int px = sp.flipx ? (cols - 1 - k) : k;
            const int py = sp.flipy ? (rows - 1 - j) : j;
            const uint16_t code = map_word(map_offset + uint32_t(px + py * cols));
            const int curx = sp.x + (k * sp.zoomx) / cols;
            const int cury = sp.y + (j * sp.zoomy) / rows;
            const int zx = sp.x + ((k + 1) * sp.zoomx) / cols - curx;
            const int zy = sp.y + ((j + 1) * sp.zoomy) / rows - cury;
            if (zx <= 0 || zy <= 0) continue;
            const uint32_t tcode = code % uint32_t(gfx_obj_.count);
            if (gfx_obj_.empty[tcode]) continue;
            const uint8_t* tile = gfx_obj_.tile(tcode); // 16 x 8

            const int W = zx * s, H = zy * s;
            const int X0n = curx * s;
            const int Y0 = (cury - c.y0) * s;
            const int ys = std::max(0, -Y0), ye = std::min(H, c.h - Y0);
            if (ys >= ye) continue;
            const int pen_base = sp.color << 4;
            uint8_t sxtab[16 * 16];
            for (int xx = 0; xx < W && xx < 256; ++xx) {
                const int sx = (xx * 16) / W;
                sxtab[xx] = uint8_t(sp.flipx ? 15 - sx : sx);
            }
            for (int yy = ys; yy < ye; ++yy) {
                int sy = (yy * 8) / H;
                if (sp.flipy) sy = 7 - sy;
                const uint8_t* srow = tile + sy * 16;
                const int line = (Y0 + yy) / s;
                const float row_inv = ground_rule ? std::max(inv, road_depth_.inv(0, line)) : inv;
                const int rshift = (row_inv == inv) ? shift : eye.shift_px(row_inv, s);
                const int RX0 = X0n + rshift;
                const int rxs = std::max(0, -RX0), rxe = std::min(std::min(W, 256), c.w - RX0);
                if (rxs >= rxe) continue;
                uint16_t* dp = c.pen.data() + size_t(Y0 + yy) * c.w + RX0;
                uint8_t*  pp = c.pri.data() + size_t(Y0 + yy) * c.w + RX0;
                for (int xx = rxs; xx < rxe; ++xx) {
                    const uint8_t pix = srow[sxtab[xx]];
                    if (!pix) continue;
                    if (((1u << (pp[xx] & 0x1f)) & pmask) == 0) dp[xx] = uint16_t(pen_base + pix);
                    pp[xx] = 31;
                }
            }
        }
    }
}

// ---------------------------------------------------------------------------
// Debugging
// ---------------------------------------------------------------------------
void TaitoZExt::dump_sprites(FILE* f) const
{
    std::vector<Sprite> v;
    list_sprites(v);
    std::fprintf(f, "  spriteframe %02x, %zu sprites\n", spriteframe_, v.size());
    for (const auto& sp : v) {
        const int bottom = sp.y + sp.zoomy - first_row_;
        const float ginv = (bottom >= 0 && bottom < screen_h_) ? line_inv_[size_t(bottom)] : -1.0f;
        std::fprintf(f, "  spr %4d tile %04x zx %02x zy %02x x %4d y %4d bottom %4d pri %d col %02x  inv %.3f ground %.3f\n", sp.index,
                     sp.tile, sp.zoomx - 1, sp.zoomy - 1, sp.x, sp.y - first_row_, bottom, sp.priority, sp.color,
                     float(sp.zoomy) / float(full_zoom_ + 1), ginv);
    }
}

void TaitoZExt::dump_road(FILE* f) const
{
    if (use_scp_) {
        std::fprintf(f, "scp ctrl:");
        for (int i = 0; i < 0x18; ++i) std::fprintf(f, " %04x", scp_.ctrl[i]);
        std::fprintf(f, "\n");
        const bool dbl = scp_.ctrl[0xf] & 0x80;
        for (int line = 0; line < screen_h_; line += 6) {
            const int y = line + first_row_;
            std::fprintf(f, "  y %3d", line);
            for (int L = 2; L < 4; ++L) {
                const uint32_t zoomy = uint32_t(0x10000 - ((scp_.ctrl[8 + L] & 0xff) - 0x7f) * 512);
                const uint32_t y_index = (uint32_t(scp_.ctrl[4 + L]) << 16) + uint32_t(y - scp_.y_offset) * zoomy;
                const uint32_t colb = (dbl ? 0x5400u : 0x3400u) + uint32_t(L - 2) * 0x200;
                const int src_y = int(((y_index >> 16) + scp_.ram.w(colb + uint32_t((y - scp_.y_offset) & 0x1ff))) & 0x1ff);
                const uint32_t rzb = (dbl ? 0x5000u : 0x3000u) + uint32_t(L - 2) * 0x200;
                const uint32_t rsb = (dbl ? 0x4000u : 0x2000u) + uint32_t(L) * 0x200;
                std::fprintf(f, " | L%d sy %3d rz %04x rs %04x", L, src_y, scp_.ram.w(rzb + uint32_t(src_y)), scp_.ram.w(rsb + uint32_t(src_y)));
            }
            std::fprintf(f, "\n");
        }
    }
    std::fprintf(f, "plane h0 %.2f\n", plane_h0_);
    std::fprintf(f, "road ctrl %04x  cpua_ctrl %02x  scp pri %04x  pc A %06x B %06x%s  sound cmds %u\n", rod_.control(), cpua_ctrl_,
                 scp_.bg_priority(), cpu_a_->pc(), cpu_b_->pc(), cpu_b_->halted() ? " (held)" : "", syt_.commands_seen);
    for (int line = 0; line < screen_h_; line += 4) {
        int ga, gb;
        rod_.line_gfx(line + first_row_, road_params_, ga, gb);
        float wa, wb;
        rod_.line_widths(line + first_row_, road_params_, wa, wb);
        std::fprintf(f, "  line %3d  A gfx %4d width %6.1f | B gfx %4d width %6.1f | inv %.3f\n", line, ga, wa, gb, wb,
                     road_depth_.inv(0, line));
    }
}

// ---------------------------------------------------------------------------
// Rendering
// ---------------------------------------------------------------------------
float TaitoZExt::road_inv_for_row(int g) const
{
    if (g < 0) return 0.0f;
    if (g >= 512) g -= 512;
    return (float(g) + 0.5f) / car_row_;
}

void TaitoZExt::begin_render(const stereo::Settings&)
{
    if (g_ == TZGame::Enforce) road_params_.palette_offs = ((out_ & 0xc0) >> 6) << 6;
    list_sprites(frame_sprites_);
    road_depth_.begin(screen_h_);
    line_inv_.fill(0.0f);
    switch (depth_mode_) {
        case DepthMode::Road:
            for (int line = 0; line < screen_h_; ++line) {
                int ga, gb;
                rod_.line_gfx(line + first_row_, road_params_, ga, gb);
                line_inv_[size_t(line)] = road_inv_for_row(ga >= 0 ? ga : gb);
            }
            break;
        case DepthMode::SpritePlane: {
            // horizon = where objects of zoom z stand z + 1 lines higher. The
            // bottom parts of all grounded objects agree on it, while stacked
            // parts, flying things and HUD icons scatter: take the estimate
            // most sprites share (within 2 lines), the lower one on ties.
            std::vector<int> h;
            for (const auto& sp : frame_sprites_) {
                if (sp.zoomy < 4 || sp.zoomy >= 0x30) continue;
                const int bottom = sp.y + sp.zoomy - first_row_;
                if (bottom < 0 || bottom > screen_h_) continue;
                h.push_back(bottom - sp.zoomy);
            }
            int best = -1, best_n = 0;
            for (int cand : h) {
                int n = 0;
                for (int o : h) n += std::abs(o - cand) <= 2;
                if (n > best_n || (n == best_n && cand > best)) { best = cand; best_n = n; }
            }
            if (best_n >= 3 && best > 40 && best < screen_h_ - 40) plane_h0_ += (float(best) - plane_h0_) * 0.35f;
            for (int line = 0; line < screen_h_; ++line)
                if (float(line) > plane_h0_) line_inv_[size_t(line)] = (float(line) - plane_h0_) / plane_den_;
            break;
        }
        case DepthMode::ScpRowZoom: {
            // road layers BG3 / BG2: magnification 0x10000 / x_step per line
            const uint16_t pri_reg = scp_.ctrl[0xf];
            const bool dbl = pri_reg & 0x80;
            for (int line = 0; line < screen_h_; ++line) {
                const int y = line + first_row_;
                for (int L = 3; L >= 2; --L) {
                    if (!(pri_reg & (L - 1))) continue;
                    const uint32_t zoomy = uint32_t(0x10000 - ((scp_.ctrl[8 + L] & 0xff) - 0x7f) * 512);
                    const uint32_t y_index = (uint32_t(scp_.ctrl[4 + L]) << 16) + (uint32_t(scp_.ctrl[0x14 + L] & 0xff) << 8) +
                                             uint32_t(y - scp_.y_offset) * zoomy;
                    const uint32_t colb = (dbl ? 0x5400u : 0x3400u) + uint32_t(L - 2) * 0x200;
                    const uint32_t src_y = ((y_index >> 16) + scp_.ram.w(colb + uint32_t((y - scp_.y_offset) & 0x1ff))) & 0x1ff;
                    if (src_y == 0x1ff) continue; // unused rows point at the empty last row
                    const uint32_t rzb = (dbl ? 0x5000u : 0x3000u) + uint32_t(L - 2) * 0x200;
                    const int rz = scp_.ram.w(rzb + src_y) & 0xff;
                    const float x_step = float(0x10000 - (scp_.ctrl[8 + L] & 0xff00) - rz * 256);
                    if (x_step <= 0.0f) continue;
                    line_inv_[size_t(line)] = 65536.0f / x_step / scp_m_car_;
                    break;
                }
            }
            break;
        }
    }
    for (int line = 0; line < screen_h_; ++line) road_depth_.set_line_inv(0, line, line_inv_[size_t(line)]);
    road_depth_.finish_direct();
    update_feel();
}

void TaitoZExt::update_feel()
{
    fb_ = Feedback{};
    auto inv = [&](int line) { return line_inv_[size_t(line)]; };
    if (g_ == TZGame::SCI || g_ == TZGame::DblAxle) {
        road_feel(screen_h_, SCREEN_W * 0.5f, float(SCREEN_W),
                  [&](int line, float& l, float& r) { return rod_.line_span(line + first_row_, road_params_, SCREEN_W, l, r); }, inv, fb_);
    } else if (g_ == TZGame::RacingB) {
        // the road is a tile layer: find the grey tarmac on each line
        Canvas& c = feel_canvas_;
        c.setup(SCREEN_W, screen_h_, first_row_, 1);
        c.clear(0);
        scp_.draw(2, c, false, 1, 0);
        scp_.draw(3, c, false, 1, 0);
        road_feel(screen_h_, SCREEN_W * 0.5f, float(SCREEN_W),
                  [&](int line, float& l, float& r) {
                      const uint16_t* row = c.pen.data() + size_t(line) * size_t(c.w);
                      const uint8_t* pri = c.pri.data() + size_t(line) * size_t(c.w);
                      return longest_run(c.w, [&](int x) {
                          if (!pri[x]) return false;
                          const uint32_t p = pal_rgb_[row[x] & 0xfff];
                          const int r = p & 0xff, g = (p >> 8) & 0xff, b = (p >> 16) & 0xff;
                          const int mx = std::max({r, g, b}), mn = std::min({r, g, b});
                          return mx - mn < 40 && mx > 50 && mx < 230; // grey
                      }, l, r);
                  }, inv, fb_);
    }
}

Feedback TaitoZExt::feedback() const
{
    Feedback f = fb_;
    switch (g_) {
        case TZGame::SCI: f.speed_kmh = float(ram_a_.r16(0x1964)) * 0.3255f; f.top_kmh = 300.0f; break; // mph x 4.94
        case TZGame::DblAxle: f.speed_kmh = float(ram_a_.r16(0x87a)); f.top_kmh = 220.0f; break;
        case TZGame::RacingB: f.speed_kmh = float(shared_.r16(0x4166)); f.top_kmh = 320.0f; break;
        default: break; // flight / shooting games: no speed
    }
    return f;
}

void TaitoZExt::render(const RenderOptions& opt, Image& out)
{
    Canvas& c = canvas_[opt.eye.sign > 0 ? 1 : 0];
    c.setup(SCREEN_W, screen_h_, first_row_, std::clamp(opt.scale, 1, 16));
    const bool flat = !road_depth_.active();
    stereo::Eye e = flat ? stereo::Eye{} : opt.eye;
    const int s = c.scale;
    const int hud_shift = e.shift_px(e.inv_hud, s);
    auto road = [&] {
        if (depth_mode_ == DepthMode::ScpRowZoom) rod_.draw(c, road_params_, [&](int) { return hud_shift; }); // mirror
        else rod_.draw(c, road_params_, [&](int y) { return e.shift_px(road_depth_.inv(0, y - first_row_), s); });
    };
    // per-line shifts for tile layers that show the ground (Aqua Jack's
    // water, Racing Beat's road)
    int ground_shift[256];
    const float off_ground = depth_mode_ == DepthMode::ScpRowZoom ? stereo::INV_NEAR_BG : stereo::INV_FAR;
    for (int line = 0; line < screen_h_ && line < 256; ++line) {
        const float v = line_inv_[size_t(line)];
        ground_shift[line] = e.shift_px(v > 0.0f ? v : off_ground, s);
    }
    const int* gs = depth_mode_ == DepthMode::Road ? nullptr : ground_shift;

    static const int layer_mask = [] { const char* v = std::getenv("VP_TZ_LAYERS"); return v ? std::atoi(v) : 255; }();
    c.clear(0);
    const uint32_t* pal = (g_ == TZGame::Enforce || g_ == TZGame::AquaJack) ? pcr_.rgba() : pal_rgb_.data();
    if (!use_scp_) {
        const int bottom = scn_.bottom_layer();
        if (layer_mask & 1) scn_.draw(bottom, c, true, 0, e.shift_px(stereo::INV_FAR, s), gs);
        if (layer_mask & 2) scn_.draw(bottom ^ 1, c, false, 1, e.shift_px(gs ? stereo::INV_FAR : stereo::INV_NEAR_BG, s), gs);
        if (layer_mask & 4) road();
        if (layer_mask & 8) scn_.draw(2, c, false, 4, e.shift_px(e.inv_hud, s));
        if (layer_mask & 16) draw_sprites(c, e);
    } else {
        const int l0 = scp_.layer_at(0), l1 = scp_.layer_at(1), l2 = scp_.layer_at(2), l3 = scp_.layer_at(3);
        const int far = e.shift_px(stereo::INV_FAR, s), near = e.shift_px(stereo::INV_NEAR_BG, s);
        const int hud = e.shift_px(e.inv_hud, s);
        auto M = [&](int bit) { return (layer_mask & (1 << bit)) != 0; };
        if (M(0)) scp_.draw(l0, c, true, 0, far);
        if (g_ == TZGame::DblAxle) {
            if (M(1)) scp_.draw(l1, c, false, 0, far);
            if (M(2)) scp_.draw(l2, c, false, 1, near);
            if (M(5)) road();
            if (M(6)) draw_sprites(c, e);
            if (M(3)) scp_.draw(l3, c, false, 4, hud);  // big numeric displays
            if (M(4)) scp_.draw(4, c, false, 0, hud);   // text
        } else {
            if (M(1)) scp_.draw(l1, c, false, 0, far);
            if (M(2)) scp_.draw(l2, c, false, 2, near, l2 >= 2 ? gs : nullptr);
            if (M(3)) scp_.draw(l3, c, false, 2, near, l3 >= 2 ? gs : nullptr);
            if (M(5)) road();
            if (M(6)) draw_sprites(c, e);
            if (M(4)) scp_.draw(4, c, false, 4, hud);
        }
    }

    out.resize(c.w, c.h);
    for (size_t i = 0; i < out.px.size(); ++i) out.px[i] = pal[c.pen[i] & 0xfff];
}

} // namespace vp
