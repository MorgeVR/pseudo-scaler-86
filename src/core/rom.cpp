#include <vector>
#include <string>
#include <cstdint>
#include <cstdio>
#include <utility>
#include "core/rom.h"
#include "core/log.h"

#include <algorithm>
#include <cctype>
#include <filesystem>
#include <fstream>
#include <stdexcept>

#include "miniz.h"

namespace vp {

uint32_t crc32_of(const uint8_t* data, size_t len)
{
    return static_cast<uint32_t>(mz_crc32(MZ_CRC32_INIT, data, len));
}

static std::string lower(std::string s)
{
    std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) { return std::tolower(c); });
    return s;
}

bool RomSet::open(const std::string& path, std::string& err)
{
    files_.clear();
    by_crc_.clear();
    return add(path, err);
}

bool RomSet::add(const std::string& path, std::string& err)
{
    namespace fs = std::filesystem;

    if (fs::is_directory(path)) {
        for (auto& e : fs::directory_iterator(path)) {
            if (!e.is_regular_file()) continue;
            std::ifstream f(e.path(), std::ios::binary);
            std::vector<uint8_t> d((std::istreambuf_iterator<char>(f)), {});
            files_.emplace(lower(e.path().filename().string()), std::move(d));
        }
    } else {
        mz_zip_archive zip{};
        if (!mz_zip_reader_init_file(&zip, path.c_str(), 0)) {
            err = "cannot open ROM archive: " + path;
            return false;
        }
        const mz_uint n = mz_zip_reader_get_num_files(&zip);
        for (mz_uint i = 0; i < n; ++i) {
            mz_zip_archive_file_stat st;
            if (!mz_zip_reader_file_stat(&zip, i, &st) || st.m_is_directory) continue;
            std::vector<uint8_t> d(static_cast<size_t>(st.m_uncomp_size));
            if (!d.empty() && !mz_zip_reader_extract_to_mem(&zip, i, d.data(), d.size(), 0)) continue;
            std::string name = fs::path(st.m_filename).filename().string();
            files_.emplace(lower(name), std::move(d));
        }
        mz_zip_reader_end(&zip);
    }
    by_crc_.clear();
    for (auto& [name, data] : files_)
        by_crc_.emplace(crc32_of(data.data(), data.size()), name);
    if (files_.empty()) {
        err = "no files found in " + path;
        return false;
    }
    return true;
}

const std::vector<uint8_t>* RomSet::find(const RomLoad& l) const
{
    auto c = by_crc_.find(l.crc);
    if (c != by_crc_.end()) return &files_.at(c->second);
    return nullptr;
}

bool RomSet::build(const std::vector<RegionSpec>& specs, std::string& err)
{
    std::string problems;
    regions_.clear();
    for (const auto& spec : specs) {
        Region r(spec.size, spec.fill);
        bool region_ok = true;
        std::string region_problems;
        const std::vector<uint8_t>* last = nullptr;
        for (const auto& l : spec.loads) {
            const std::vector<uint8_t>* src = nullptr;
            if (l.type == LoadType::Continue) {
                src = last;
            } else {
                src = find(l);
                if (!src) {
                    auto it = files_.find(lower(l.name));
                    if (it != files_.end()) {
                        char buf[160];
                        std::snprintf(buf, sizeof buf, "  bad CRC  %s (got %08x, want %08x)\n", l.name,
                                      crc32_of(it->second.data(), it->second.size()), l.crc);
                        region_problems += buf;
                    } else {
                        region_problems += std::string("  missing  ") + l.name + "\n";
                    }
                    region_ok = false;
                    continue;
                }
                last = src;
            }
            if (!src) { region_ok = false; continue; }
            const uint32_t from = l.file_offset;
            if (from + l.size > src->size()) {
                region_problems += std::string("  short    ") + l.name + "\n";
                region_ok = false;
                continue;
            }
            for (uint32_t i = 0; i < l.size; ++i) {
                size_t dst;
                switch (l.type) {
                    case LoadType::Even16: dst = l.offset + size_t(i) * 2; break;
                    case LoadType::Byte32: dst = l.offset + size_t(i) * 4; break;
                    case LoadType::Skip8:  dst = l.offset + size_t(i) * 8; break;
                    case LoadType::Word64: dst = l.offset + size_t(i >> 1) * 8 + (i & 1); break;
                    case LoadType::WordSwap16: dst = l.offset + (size_t(i) ^ 1); break;
                    default:               dst = l.offset + i; break;
                }
                if (dst >= r.size()) throw std::runtime_error(std::string("ROM load overflows region ") + spec.name);
                r[dst] = (*src)[from + i];
            }
        }
        if (!region_ok && spec.optional) {
            VP_WARN("optional region %s incomplete:\n%s", spec.name, region_problems.c_str());
            continue;
        }
        problems += region_problems;
        regions_[spec.name] = std::move(r);
    }
    if (!problems.empty()) {
        err = "ROM set does not match:\n" + problems;
        return false;
    }
    return true;
}

const Region& RomSet::region(const std::string& name) const
{
    auto it = regions_.find(name);
    if (it == regions_.end()) throw std::runtime_error("no ROM region " + name);
    return it->second;
}

} // namespace vp
