#pragma once
#include <cstdint>
#include <span>
#include <type_traits>

namespace retro {
// Canonical little-endian FNV-1a, not raw object bytes (padding and
// pointers cannot participate). This is a replay checksum, not crypto.
class StateHasher {
    uint64_t hash_=14695981039346656037ull;
public:
    void byte(uint8_t b){hash_=(hash_^b)*1099511628211ull;}
    template<class T> requires std::is_integral_v<T>
    void add(T n) {
        auto value=uint64_t(n);
        for(unsigned i=0;i<sizeof(T);++i)byte(uint8_t(value>>(8*i)));
    }
    template<class... T> void fields(T... values){(add(values),...);}
    template<class R> void range(const R& values) {
        add(uint64_t(values.size()));
        for(auto n:values)add(n);
    }
    uint64_t finish()const{return hash_;}
};
inline uint64_t hash_bytes(std::span<const uint8_t> bytes) {
    StateHasher hash;hash.range(bytes);return hash.finish();
}
} // namespace retro
