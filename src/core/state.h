// Pseudo Scaler 86 - minimal binary serializer for save states.
#pragma once
#include <cstdint>
#include <cstring>
#include <string>
#include <vector>

namespace vp {

struct StateWriter {
    std::vector<uint8_t> data;
    void raw(const void* p, size_t n)
    {
        if (!n) return;
        const size_t at = data.size();
        data.resize(at + n);
        std::memcpy(data.data() + at, p, n);
    }
    template <class T> void put(const T& v) { raw(&v, sizeof(T)); }
    void bytes(const void* p, size_t n)
    {
        put(uint32_t(n));
        raw(p, n);
    }
    void blob(const std::vector<uint8_t>& v) { bytes(v.data(), v.size()); }
    void tag(const char* t) { bytes(t, std::strlen(t)); }
};

struct StateReader {
    const std::vector<uint8_t>& data;
    size_t pos = 0;
    bool ok = true;
    explicit StateReader(const std::vector<uint8_t>& d) : data(d) {}
    template <class T> void get(T& v)
    {
        if (!ok || pos + sizeof(T) > data.size()) { ok = false; return; }
        std::memcpy(&v, data.data() + pos, sizeof(T));
        pos += sizeof(T);
    }
    // reads a length-prefixed block into exactly n bytes at p
    void bytes(void* p, size_t n)
    {
        uint32_t len = 0;
        get(len);
        if (!ok || len != n || pos + n > data.size()) { ok = false; return; }
        std::memcpy(p, data.data() + pos, n);
        pos += n;
    }
    void blob(std::vector<uint8_t>& v)
    {
        uint32_t len = 0;
        get(len);
        if (!ok || pos + len > data.size()) { ok = false; return; }
        v.assign(data.begin() + long(pos), data.begin() + long(pos + len));
        pos += len;
    }
    void expect(const char* t)
    {
        std::vector<uint8_t> v;
        blob(v);
        if (!ok || std::string(v.begin(), v.end()) != t) ok = false;
    }
};

} // namespace vp
