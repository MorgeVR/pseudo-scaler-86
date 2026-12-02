// Pseudo Scaler 86 - just enough of MAME's environment to compile ported
// CPU cores (MAME code is BSD-3-Clause; see docs/THIRD_PARTY.md).
#pragma once
#include <cassert>
#include <cstdint>
#include <cstring>
#include <functional>
#include <string>

using u8 = uint8_t;
using u16 = uint16_t;
using u32 = uint32_t;
using u64 = uint64_t;
using s8 = int8_t;
using s16 = int16_t;
using s32 = int32_t;
using s64 = int64_t;
using offs_t = uint32_t;

#ifndef BIT
template <typename T> constexpr T BIT(T x, unsigned n) { return (x >> n) & T(1); }
template <typename T> constexpr T BIT(T x, unsigned n, unsigned w) { return (x >> n) & ((T(1) << w) - 1); }
#endif

// little-endian host
#define BYTE_XOR_BE(a)  ((a) ^ 1)
#define BYTE_XOR_LE(a)  (a)
#define BYTE4_XOR_BE(a) ((a) ^ 3)
#define BYTE4_XOR_LE(a) (a)
#define BYTE8_XOR_BE(a) ((a) ^ 7)
#define BYTE8_XOR_LE(a) (a)
#define WORD_XOR_BE(a)  ((a) ^ 2)
#define WORD_XOR_LE(a)  (a)

enum { CLEAR_LINE = 0, ASSERT_LINE = 1, HOLD_LINE = 2 };
enum { INPUT_LINE_IRQ0 = 0, INPUT_LINE_NMI = 32, INPUT_LINE_RESET = 33, INPUT_LINE_HALT = 34 };
enum endianness_t { ENDIANNESS_LITTLE, ENDIANNESS_BIG };

constexpr uint16_t swapendian_int16(uint16_t v) { return uint16_t((v << 8) | (v >> 8)); }
constexpr uint32_t swapendian_int32(uint32_t v) { return (v << 24) | ((v << 8) & 0xff0000) | ((v >> 8) & 0xff00) | (v >> 24); }

#define logerror(...) do {} while (0)
#ifndef LOG
#define LOG(...) do {} while (0)
#endif
#define LOGMASKED(...) do {} while (0)
#define fatalerror(...) do {} while (0)
#define ATTR_COLD
#define ATTR_UNUSED

// a memory space as seen by a ported core: big- or little-endian 16-bit
// bus, or an 8-bit bus
struct CompatBus {
    virtual ~CompatBus() = default;
    virtual uint8_t read_byte(uint32_t a) = 0;
    virtual uint16_t read_word(uint32_t a) { return uint16_t((read_byte(a) << 8) | read_byte(a + 1)); }
    virtual void write_byte(uint32_t a, uint8_t v) = 0;
    // mem_mask: which byte lanes (0xff00 = high byte at the even address)
    virtual void write_word(uint32_t a, uint16_t v, uint16_t mask = 0xffff)
    {
        if (mask & 0xff00) write_byte(a, uint8_t(v >> 8));
        if (mask & 0x00ff) write_byte(a + 1, uint8_t(v));
    }
    virtual uint32_t read_dword(uint32_t a) { return (uint32_t(read_word(a)) << 16) | read_word(a + 2); }
    virtual void write_dword(uint32_t a, uint32_t v) { write_word(a, uint16_t(v >> 16)); write_word(a + 2, uint16_t(v)); }
};

struct CompatSpace {
    CompatBus* bus = nullptr;
    uint8_t read_byte(uint32_t a) { return bus->read_byte(a); }
    uint16_t read_word(uint32_t a) { return bus->read_word(a); }
    uint16_t read_word(uint32_t a, uint16_t) { return bus->read_word(a); }
    uint32_t read_dword(uint32_t a) { return bus->read_dword(a); }
    void write_byte(uint32_t a, uint8_t v) { bus->write_byte(a, v); }
    void write_word(uint32_t a, uint16_t v, uint16_t mask = 0xffff) { bus->write_word(a, v, mask); }
    void write_dword(uint32_t a, uint32_t v) { bus->write_dword(a, v); }
};

template <int A, int B, int C, endianness_t E> struct memory_access {
    using specific = CompatSpace;
    using cache = CompatSpace;
};

// devcb stand-ins
struct compat_read16 { uint16_t operator()(uint32_t) const { return 0; } };
struct compat_write_line { void operator()(int) const {} };

// eminline.h helpers
#ifndef MAME_COMPAT_EMINLINE
#define MAME_COMPAT_EMINLINE
inline s64 mul_32x32(s32 a, s32 b) { return s64(a) * s64(b); }
inline u64 mulu_32x32(u32 a, u32 b) { return u64(a) * u64(b); }
inline s32 div_64x32_rem(s64 a, s32 b, s32& remainder)
{
    const s32 q = s32(a / s64(b));
    remainder = s32(a - s64(q) * s64(b));
    return q;
}
inline u32 divu_64x32_rem(u64 a, u32 b, u32& remainder)
{
    const u32 q = u32(a / u64(b));
    remainder = u32(a - u64(q) * u64(b));
    return q;
}
#endif
#ifndef MAME_COMPAT_BITSWAP
#define MAME_COMPAT_BITSWAP
template <typename T, typename U> constexpr T bitswap_impl(T, U) { return 0; }
template <unsigned N, typename T, typename... B> constexpr T bitswap(T val, B... b)
{
    static_assert(sizeof...(B) == N, "bitswap: wrong number of bits");
    const unsigned bits[] = {unsigned(b)...};
    T r = 0;
    for (unsigned i = 0; i < N; ++i) r = T((r << 1) | ((val >> bits[i]) & 1));
    return r;
}
#endif
