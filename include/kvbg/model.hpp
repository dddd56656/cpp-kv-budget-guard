#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "kvbg/json.hpp"

namespace kvbg {

struct QuantScheme {
    std::string_view name;
    uint64_t block_elems;
    uint64_t block_bytes;
    bool uncompressed_kv;
};

std::optional<QuantScheme> lookup_quant_scheme(std::string_view name);
const std::vector<QuantScheme>& all_quant_schemes();

struct ModelConfig {
    uint64_t total_params = 0;
    uint64_t active_params = 0;
    bool has_active_params = false;
    std::string weight_bits;
    std::string kv_bits;
    std::string attention;
    uint64_t n_layers = 0;
    uint64_t kv_layers = 0;
    bool has_kv_layers = false;
    uint64_t n_q_heads = 0;
    uint64_t n_kv_heads = 0;
    uint64_t head_dim = 0;
    uint64_t kv_lora_rank = 0;
    uint64_t qk_rope_head_dim = 0;
    uint64_t window_size = 0;
    uint64_t sink_tokens = 0;
    uint64_t recurrent_state_bytes_per_layer = 0;
    uint64_t total_experts = 0;
    uint64_t active_experts = 0;
};

struct WorkloadConfig {
    uint64_t seq_len = 0;
    uint64_t prompt_len = 0;
    bool has_prompt_len = false;
    uint64_t batch_size = 0;
    uint64_t block_size = 16;
    uint64_t block_metadata_bytes = 16;
    uint64_t min_batch_size = 1;
    double target_tpot_ms = 0.0;
    double target_ttft_ms = 0.0;
    uint64_t draft_tokens_per_step = 0;
};

struct HardwareConfig {
    std::string memory_mode;
    uint64_t total_memory_bytes = 0;
    double unified_usable_ratio = 0.75;
    double mem_bandwidth_gbps = 0.0;
    double peak_tflops = 0.0;
    uint64_t os_reserve_bytes = 0;
    uint64_t workspace_bytes = 0;
    bool has_os_reserve = false;
    bool has_workspace = false;
};

struct ExtrasConfig {
    uint64_t draft_params = 0;
    std::string draft_weight_bits;
    std::string draft_kv_bits;
    uint64_t draft_kv_layers = 0;
    uint64_t draft_n_kv_heads = 0;
    uint64_t draft_head_dim = 0;
    uint64_t adapter_bytes = 0;
    uint64_t adapter_count = 1;
};

struct Profile {
    std::string name;
    std::string description;
    ModelConfig model;
    WorkloadConfig workload;
    HardwareConfig hardware;
    ExtrasConfig extras;
    // Logical validation issues (missing required fields, invalid geometry, unknown schemes) -> KBG012
    std::vector<std::string> schema_issues;
};

struct ProfileLoadResult {
    bool ok = false;
    Profile profile;
    std::string error;  // Fatal parse/IO/type errors -> exit code 1
};

ProfileLoadResult load_profile_from_json(const JsonValue& root);
ProfileLoadResult load_profile_from_string(std::string_view json_text);
ProfileLoadResult load_profile_from_file(const std::string& path);

}  // namespace kvbg
