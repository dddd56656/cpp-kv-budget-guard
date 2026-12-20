#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "kvbg/model.hpp"

namespace kvbg {

struct EstimateReport {
    // Memory sizing (bytes)
    uint64_t weight_bytes = 0;
    uint64_t active_weight_bytes = 0;
    uint64_t effective_seq_len = 0;
    uint64_t kv_bytes_per_token_per_seq = 0;
    uint64_t logical_kv_bytes = 0;
    uint64_t blocks_per_seq = 0;
    uint64_t total_blocks = 0;
    uint64_t allocated_kv_bytes = 0;
    uint64_t wasted_kv_bytes = 0;
    uint64_t block_metadata_bytes = 0;
    double fragmentation_ratio = 0.0;
    uint64_t recurrent_state_bytes = 0;
    uint64_t draft_weight_bytes = 0;
    uint64_t draft_kv_bytes = 0;
    uint64_t adapter_total_bytes = 0;
    uint64_t workspace_bytes = 0;
    uint64_t os_reserve_bytes = 0;
    uint64_t base_allocated_bytes = 0;
    uint64_t overhead_extra_bytes = 0;
    uint64_t total_allocated_bytes = 0;
    uint64_t usable_memory_bytes = 0;
    uint64_t headroom_bytes = 0;
    double kv_share_of_usable = 0.0;

    // Max-fit solver
    uint64_t max_batch_size = 0;
    uint64_t max_batch_without_extras = 0;
    uint64_t max_seq_len = 0;
    bool max_seq_capped_by_swa = false;

    // Analytical Roofline bounds (NOT hardware benchmark measurements)
    double ridge_point_flops_per_byte = 0.0;
    uint64_t decode_bytes_read = 0;
    double decode_flops = 0.0;
    double decode_arithmetic_intensity = 0.0;
    double decode_mem_time_ms = 0.0;
    double decode_compute_time_ms = 0.0;
    double tpot_lower_bound_ms = 0.0;
    double decode_tokens_per_sec_ceiling = 0.0;
    std::string decode_regime = "unknown";

    uint64_t prefill_bytes_read = 0;
    double prefill_flops = 0.0;
    double prefill_arithmetic_intensity = 0.0;
    double prefill_mem_time_ms = 0.0;
    double prefill_compute_time_ms = 0.0;
    double ttft_lower_bound_ms = 0.0;
    std::string prefill_regime = "unknown";

    // Overflow flags & explanations (KBG002)
    bool u32_overflow = false;
    bool i64_overflow = false;
    bool u64_overflow = false;
    std::vector<std::string> overflow_events;

    // Geometry / scheme issues collected during loading and estimation (KBG012)
    std::vector<std::string> geometry_issues;
};

EstimateReport estimate_profile(const Profile& profile);

}  // namespace kvbg
