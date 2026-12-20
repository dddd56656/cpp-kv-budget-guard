#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

#include "kvbg/calculator.hpp"
#include "kvbg/model.hpp"
#include "kvbg/policy.hpp"
#include "kvbg/rules.hpp"

namespace kvbg {

struct AuditResult {
    std::string profile_name;
    std::string artifact_uri;
    std::string as_of_date;
    bool policy_loaded = false;
    EstimateReport estimate;
    std::vector<Finding> active_findings;
    std::vector<Finding> suppressed_findings;
    std::size_t error_count = 0;
    std::size_t warning_count = 0;
    std::size_t expired_suppressions = 0;
};

struct DiffPlanResult {
    std::string base_name;
    std::string candidate_name;
    std::string verdict;
    int64_t total_allocated_delta_bytes = 0;
    int64_t kv_allocated_delta_bytes = 0;
    int64_t max_batch_delta = 0;
    int64_t max_seq_delta = 0;
    bool base_swa_capped = false;
    bool candidate_swa_capped = false;
    double tpot_delta_ms = 0.0;
    double ttft_delta_ms = 0.0;
    double decode_tps_delta = 0.0;
    double fragmentation_delta = 0.0;
    std::vector<Finding> new_findings;
    std::vector<Finding> resolved_findings;
    std::size_t new_errors = 0;
    std::size_t new_warnings = 0;
    std::size_t resolved_errors = 0;
    std::size_t resolved_warnings = 0;
    AuditResult base_audit;
    AuditResult candidate_audit;
};

AuditResult audit_profile(const Profile& profile,
                          const Policy& policy,
                          const std::string& as_of_date,
                          const std::string& artifact_uri);

DiffPlanResult diff_plans(const AuditResult& base_audit,
                          const AuditResult& candidate_audit);

int compute_audit_exit_code(const AuditResult& result, bool strict);
int compute_diff_exit_code(const DiffPlanResult& diff, bool strict);

}  // namespace kvbg
