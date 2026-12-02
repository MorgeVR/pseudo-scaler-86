// Pseudo Scaler 86 - ROM set loading and MAME-style region building.
//
// A game describes its ROM regions declaratively (RegionSpec). The loader
// opens a MAME zip (or a directory), matches every chip by CRC32 first and
// file name second, and assembles each region with the same interleaving
// rules MAME uses (ROM_LOAD, ROM_LOAD16_BYTE, ROM_LOAD32_BYTE, ...).
#pragma once
#include <cstdint>
#include <map>
#include <string>
#include <vector>

namespace vp {

enum class LoadType {
    Bytes,       // ROM_LOAD: contiguous
    Even16,      // ROM_LOAD16_BYTE: every 2nd byte from offset
    Byte32,      // ROM_LOAD32_BYTE: every 4th byte from offset
    Continue,    // ROM_CONTINUE: rest of the previous file, at offset
    Skip8,       // ROMX_LOAD(..., ROM_SKIP(7)): every 8th byte from offset
    WordSwap16,  // ROM_LOAD16_WORD_SWAP: 16-bit words, bytes swapped
    Word64,      // ROM_LOAD64_WORD: 2 bytes, then skip 6
};

struct RomLoad {
    const char* name;
    uint32_t    crc;
    uint32_t    size;     // bytes taken from the file (for Continue: bytes of the remainder)
    uint32_t    offset;   // destination offset in the region
    LoadType    type = LoadType::Bytes;
    uint32_t    file_offset = 0; // source offset in the file (used by Continue)
};

struct RegionSpec {
    const char*          name;
    uint32_t             size;
    std::vector<RomLoad> loads;
    uint8_t              fill = 0x00;
    bool                 optional = false; // e.g. PROMs not needed to run
};

using Region = std::vector<uint8_t>;

class RomSet {
public:
    // Opens a .zip or a directory. Returns false with a message on failure.
    bool open(const std::string& path, std::string& err);
    // Adds the files of another zip / directory (a MAME parent set for a
    // clone). Files already present keep priority.
    bool add(const std::string& path, std::string& err);

    // Builds every region. On failure 'err' lists all missing / bad chips.
    bool build(const std::vector<RegionSpec>& specs, std::string& err);

    const Region& region(const std::string& name) const;
    bool has_region(const std::string& name) const { return regions_.count(name) != 0; }

private:
    const std::vector<uint8_t>* find(const RomLoad& l) const;

    std::map<std::string, std::vector<uint8_t>> files_;   // lower-case name -> data
    std::map<uint32_t, std::string>              by_crc_;
    std::map<std::string, Region>                regions_;
};

uint32_t crc32_of(const uint8_t* data, size_t len);

} // namespace vp
