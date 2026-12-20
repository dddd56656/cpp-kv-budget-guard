#pragma once

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

#include "kvbg/json.hpp"

namespace kvbg {

struct SuppressionEntry {
    std::string rule_id;
    std::string reason;
    std::string owner;
    std::string expires;
};

struct Policy {
    double max_kv_share = 0.50;
    double max_fragmentation = 0.25;
    bool require_compressed_kv = false;
    double min_ridge_ratio = 0.02;
    uint64_t min_os_reserve_bytes_discrete = 512ull * 1024ull * 1024ull;
    uint64_t min_os_reserve_bytes_unified = 1024ull * 1024ull * 1024ull;
    uint64_t min_workspace_bytes = 256ull * 1024ull * 1024ull;
    std::vector<SuppressionEntry> suppressions;
    bool loaded_from_file = false;
};

struct PolicyLoadResult {
    bool ok = false;
    Policy policy;
    std::string error;
};

bool is_valid_iso_date(std::string_view date);
std::string current_utc_date();

PolicyLoadResult load_policy_from_json(const JsonValue& root);
PolicyLoadResult load_policy_from_string(std::string_view json_text);
PolicyLoadResult load_policy_from_file(const std::string& path);

}  // namespace kvbg
