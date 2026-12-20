#pragma once

#include <cstdint>
#include <limits>
#include <optional>
#include <vector>

namespace kvbg {

inline uint64_t checked_add(uint64_t a, uint64_t b, bool& overflow) {
    if (a > std::numeric_limits<uint64_t>::max() - b) {
        overflow = true;
        return std::numeric_limits<uint64_t>::max();
    }
    return a + b;
}

inline uint64_t checked_mul(uint64_t a, uint64_t b, bool& overflow) {
    if (a == 0 || b == 0) {
        return 0;
    }
    if (a > std::numeric_limits<uint64_t>::max() / b) {
        overflow = true;
        return std::numeric_limits<uint64_t>::max();
    }
    return a * b;
}

inline std::optional<uint64_t> checked_ceil_div(uint64_t num, uint64_t den) {
    if (den == 0) {
        return std::nullopt;
    }
    if (num == 0) {
        return uint64_t{0};
    }
    return (num - 1) / den + 1;
}

// Computes ceil(count / block_elems) * block_bytes with exact uint64_t overflow checks.
inline uint64_t checked_block_bytes(uint64_t count,
                                    uint64_t block_elems,
                                    uint64_t block_bytes,
                                    bool& overflow) {
    if (block_elems == 0) {
        overflow = true;
        return std::numeric_limits<uint64_t>::max();
    }
    if (count == 0 || block_bytes == 0) {
        return 0;
    }
    const auto blocks = checked_ceil_div(count, block_elems);
    if (!blocks.has_value()) {
        overflow = true;
        return std::numeric_limits<uint64_t>::max();
    }
    return checked_mul(*blocks, block_bytes, overflow);
}

inline uint64_t exact_u64_mul(const std::vector<uint64_t>& factors, bool& overflow) {
    uint64_t acc = 1;
    for (uint64_t f : factors) {
        if (f == 0) {
            return 0;
        }
    }
    for (uint64_t f : factors) {
        acc = checked_mul(acc, f, overflow);
        if (overflow) {
            return std::numeric_limits<uint64_t>::max();
        }
    }
    return acc;
}

inline bool naive_u32_mul_overflow(const std::vector<uint64_t>& factors) {
    for (uint64_t f : factors) {
        if (f == 0) {
            return false;
        }
    }
    uint64_t acc = 1;
    constexpr uint64_t kMax = std::numeric_limits<uint32_t>::max();
    for (uint64_t f : factors) {
        if (f > kMax || acc > kMax / f) {
            return true;
        }
        acc *= f;
    }
    return false;
}

inline bool naive_i64_mul_overflow(const std::vector<uint64_t>& factors) {
    for (uint64_t f : factors) {
        if (f == 0) {
            return false;
        }
    }
    uint64_t acc = 1;
    constexpr uint64_t kMax = static_cast<uint64_t>(std::numeric_limits<int64_t>::max());
    for (uint64_t f : factors) {
        if (f > kMax || acc > kMax / f) {
            return true;
        }
        acc *= f;
    }
    return false;
}

}  // namespace kvbg
