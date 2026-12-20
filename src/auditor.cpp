#include "kvbg/auditor.hpp"

#include <algorithm>
#include <iomanip>
#include <limits>
#include <map>
#include <sstream>

namespace kvbg {

namespace {

bool is_blank(std::string_view s) {
    for (char ch : s) {
        if (ch != ' ' && ch != '\t' && ch != '\r' && ch != '\n') {
            return false;
        }
    }
    return true;
}

std::string fmt_mib(uint64_t bytes) {
    std::ostringstream oss;
    oss << std::fixed << std::setprecision(2) << (static_cast<double>(bytes) / (1024.0 * 1024.0))
        << " MiB";
    return oss.str();
}

std::string fmt_pct(double ratio) {
    std::ostringstream oss;
    oss << std::fixed << std::setprecision(1) << (ratio * 100.0) << "%";
    return oss.str();
}

std::string fmt_num(double v, int prec = 2) {
    std::ostringstream oss;
    oss << std::fixed << std::setprecision(prec) << v;
    return oss.str();
}

int64_t saturating_diff(uint64_t candidate, uint64_t base) {
    constexpr uint64_t kMaxI64 = static_cast<uint64_t>(std::numeric_limits<int64_t>::max());
    if (candidate >= base) {
        const uint64_t d = candidate - base;
        return (d > kMaxI64) ? std::numeric_limits<int64_t>::max() : static_cast<int64_t>(d);
    }
    const uint64_t d = base - candidate;
    if (d > kMaxI64) {
        return std::numeric_limits<int64_t>::min();
    }
    return -static_cast<int64_t>(d);
}

void push_finding(std::vector<Finding>& raw,
                  std::string_view rule_id,
                  std::string message,
                  const std::string& uri) {
    const RuleDefinition* def = find_rule(rule_id);
    Finding f;
    f.rule_id = std::string(rule_id);
    f.severity = def ? def->severity : Severity::Error;
    f.message = std::move(message);
    f.uri = uri;
    raw.push_back(std::move(f));
}

}  // namespace

AuditResult audit_profile(const Profile& profile,
                          const Policy& policy,
                          const std::string& as_of_date,
                          const std::string& artifact_uri) {
    AuditResult res;
    res.profile_name = profile.name.empty() ? "<unnamed>" : profile.name;
    res.artifact_uri = artifact_uri;
    res.as_of_date = as_of_date;
    res.policy_loaded = policy.loaded_from_file;
    res.estimate = estimate_profile(profile);

    const auto& est = res.estimate;
    const auto& m = profile.model;
    const auto& w = profile.workload;
    const auto& h = profile.hardware;

    std::vector<Finding> raw;

    // KBG001: Total allocated memory exceeds usable memory budget (OOM risk).
    if (est.u64_overflow || (est.usable_memory_bytes > 0 &&
                             est.total_allocated_bytes > est.usable_memory_bytes)) {
        push_finding(raw, "KBG001",
                     "Total allocated memory (" + fmt_mib(est.total_allocated_bytes) +
                         ") exceeds usable budget (" + fmt_mib(est.usable_memory_bytes) + ").",
                     artifact_uri);
    }

    // KBG002: Integer overflow in naive u32/i64 or exact u64 sizing math.
    if (est.u32_overflow || est.i64_overflow || est.u64_overflow) {
        std::string msg = "Integer overflow detected:";
        for (std::size_t i = 0; i < est.overflow_events.size(); ++i) {
            msg += (i == 0 ? " " : "; ");
            msg += est.overflow_events[i];
        }
        msg += ".";
        push_finding(raw, "KBG002", std::move(msg), artifact_uri);
    }

    // KBG003: Unified-memory host OS/wired-memory safety limit violated.
    if (h.memory_mode == "unified" && est.usable_memory_bytes > 0 &&
        (est.u64_overflow || est.total_allocated_bytes > est.usable_memory_bytes)) {
        push_finding(raw, "KBG003",
                     "Unified-memory allocation (" + fmt_mib(est.total_allocated_bytes) +
                         ") violates usable safety limit (" +
                         fmt_pct(h.unified_usable_ratio) + " of " + fmt_mib(h.total_memory_bytes) +
                         " = " + fmt_mib(est.usable_memory_bytes) + ").",
                     artifact_uri);
    }

    // KBG004: KV cache dominates usable memory budget.
    if (est.usable_memory_bytes > 0 && est.kv_share_of_usable >= policy.max_kv_share) {
        push_finding(raw, "KBG004",
                     "KV cache + block metadata consumes " + fmt_pct(est.kv_share_of_usable) +
                         " of usable memory (threshold: " + fmt_pct(policy.max_kv_share) + ").",
                     artifact_uri);
    }

    // KBG005: PagedAttention block internal fragmentation exceeds threshold.
    if (est.allocated_kv_bytes > 0 && est.fragmentation_ratio > policy.max_fragmentation) {
        push_finding(raw, "KBG005",
                     "PagedAttention internal fragmentation is " +
                         fmt_pct(est.fragmentation_ratio) + " (" + fmt_mib(est.wasted_kv_bytes) +
                         " wasted out of " + fmt_mib(est.allocated_kv_bytes) +
                         ", threshold: " + fmt_pct(policy.max_fragmentation) + ").",
                     artifact_uri);
    }

    // KBG006: Uncompressed KV cache used under policy requirement or memory/KV pressure.
    if (const auto kv_scheme = lookup_quant_scheme(m.kv_bits)) {
        const bool under_pressure =
            est.u64_overflow ||
            (est.usable_memory_bytes > 0 && est.total_allocated_bytes > est.usable_memory_bytes) ||
            est.kv_share_of_usable >= policy.max_kv_share;
        if (kv_scheme->uncompressed_kv && (policy.require_compressed_kv || under_pressure)) {
            push_finding(raw, "KBG006",
                         "Uncompressed KV cache format '" + m.kv_bits +
                             "' is used while policy or memory pressure requires quantized/MLA/SWA KV.",
                         artifact_uri);
        }
    }

    // KBG007: Decode TPOT SLA violated or MoE active-expert bandwidth bottleneck exceeds target.
    if (w.target_tpot_ms > 0.0) {
        const bool is_moe = (m.total_experts > 0 && m.active_experts > 0);
        if (est.tpot_lower_bound_ms > w.target_tpot_ms) {
            std::string msg = "Theoretical TPOT lower bound (" +
                              fmt_num(est.tpot_lower_bound_ms) + " ms) exceeds target (" +
                              fmt_num(w.target_tpot_ms) + " ms)";
            if (is_moe && est.decode_mem_time_ms > w.target_tpot_ms) {
                msg += "; MoE active-expert bandwidth time alone is " +
                       fmt_num(est.decode_mem_time_ms) + " ms (" +
                       std::to_string(m.active_experts) + "/" + std::to_string(m.total_experts) +
                       " experts)";
            }
            msg += ".";
            push_finding(raw, "KBG007", std::move(msg), artifact_uri);
        }
    }

    // KBG008: Decode arithmetic intensity far below hardware ridge point.
    if (est.ridge_point_flops_per_byte > 0.0 && est.decode_bytes_read > 0) {
        const double threshold_ai = est.ridge_point_flops_per_byte * policy.min_ridge_ratio;
        if (est.decode_arithmetic_intensity < threshold_ai) {
            push_finding(raw, "KBG008",
                         "Decode arithmetic intensity (" +
                             fmt_num(est.decode_arithmetic_intensity) +
                             " FLOP/B) is below " + fmt_pct(policy.min_ridge_ratio) +
                             " of ridge point (" + fmt_num(est.ridge_point_flops_per_byte) +
                             " FLOP/B; strongly memory-bandwidth bound).",
                         artifact_uri);
        }
    }

    // KBG009: Missing or undersized OS reserve or activation workspace.
    const uint64_t min_os = (h.memory_mode == "unified") ? policy.min_os_reserve_bytes_unified
                                                         : policy.min_os_reserve_bytes_discrete;
    if (h.os_reserve_bytes == 0 || h.os_reserve_bytes < min_os) {
        push_finding(raw, "KBG009",
                     "OS/driver reserve (" + fmt_mib(h.os_reserve_bytes) +
                         ") is missing or below minimum policy headroom (" + fmt_mib(min_os) +
                         ").",
                     artifact_uri);
    }
    if (h.workspace_bytes == 0 || h.workspace_bytes < policy.min_workspace_bytes) {
        push_finding(raw, "KBG009",
                     "Activation/scratchpad workspace (" + fmt_mib(h.workspace_bytes) +
                         ") is missing or below minimum policy headroom (" +
                         fmt_mib(policy.min_workspace_bytes) + ").",
                     artifact_uri);
    }

    // KBG010: Speculative draft or LoRA/adapter overhead pushes over budget or below min_batch.
    if (est.overhead_extra_bytes > 0) {
        const bool breaks_budget = (est.base_allocated_bytes <= est.usable_memory_bytes) &&
                                   (est.u64_overflow ||
                                    est.total_allocated_bytes > est.usable_memory_bytes);
        const bool breaks_min_batch = (w.min_batch_size > 0) &&
                                      (est.max_batch_without_extras >= w.min_batch_size) &&
                                      (est.max_batch_size < w.min_batch_size);
        if (breaks_budget || breaks_min_batch) {
            std::string msg = "Draft/adapter overhead (" + fmt_mib(est.overhead_extra_bytes) +
                              ")";
            if (breaks_budget) {
                msg += " pushes allocation over usable budget (" +
                       fmt_mib(est.base_allocated_bytes) + " base -> " +
                       fmt_mib(est.total_allocated_bytes) + " total vs " +
                       fmt_mib(est.usable_memory_bytes) + " usable)";
            }
            if (breaks_min_batch) {
                if (breaks_budget) {
                    msg += " and";
                }
                msg += " drops max batch from " + std::to_string(est.max_batch_without_extras) +
                       " to " + std::to_string(est.max_batch_size) + " (min_batch_size=" +
                       std::to_string(w.min_batch_size) + ")";
            }
            msg += ".";
            push_finding(raw, "KBG010", std::move(msg), artifact_uri);
        }
    }

    // KBG012: Unsupported schemes, invalid geometry, or missing required fields.
    for (const auto& issue : est.geometry_issues) {
        push_finding(raw, "KBG012", issue + ".", artifact_uri);
    }

    // Evaluate policy suppressions (emitting KBG011 for invalid or expired entries).
    std::map<std::string, SuppressionEntry> active_suppressions;
    for (const auto& sup : policy.suppressions) {
        if (sup.rule_id.empty() || !find_rule(sup.rule_id)) {
            push_finding(raw, "KBG011",
                         "Policy suppression references unknown rule_id '" + sup.rule_id + "'.",
                         artifact_uri);
            continue;
        }
        if (sup.rule_id == "KBG011") {
            push_finding(raw, "KBG011",
                         "Rule KBG011 itself cannot be suppressed by policy.", artifact_uri);
            continue;
        }
        if (is_blank(sup.reason) || is_blank(sup.owner) || is_blank(sup.expires)) {
            push_finding(raw, "KBG011",
                         "Policy suppression for " + sup.rule_id +
                             " lacks required reason, owner, or expires field.",
                         artifact_uri);
            continue;
        }
        if (!is_valid_iso_date(sup.expires)) {
            push_finding(raw, "KBG011",
                         "Policy suppression for " + sup.rule_id +
                             " has invalid expires date '" + sup.expires + "' (expected YYYY-MM-DD).",
                         artifact_uri);
            continue;
        }
        if (as_of_date > sup.expires) {
            ++res.expired_suppressions;
            push_finding(raw, "KBG011",
                         "Policy suppression for " + sup.rule_id + " (owner: " + sup.owner +
                             ") expired on " + sup.expires + " (as-of " + as_of_date + ").",
                         artifact_uri);
            continue;
        }
        active_suppressions[sup.rule_id] = sup;
    }

    for (auto& f : raw) {
        const auto it = active_suppressions.find(f.rule_id);
        if (it != active_suppressions.end()) {
            f.suppressed = true;
            f.suppression_reason = it->second.reason;
            f.suppression_owner = it->second.owner;
            f.suppression_expires = it->second.expires;
            res.suppressed_findings.push_back(std::move(f));
        } else {
            if (f.severity == Severity::Error) {
                ++res.error_count;
            } else {
                ++res.warning_count;
            }
            res.active_findings.push_back(std::move(f));
        }
    }

    return res;
}

DiffPlanResult diff_plans(const AuditResult& base_audit,
                          const AuditResult& candidate_audit) {
    DiffPlanResult diff;
    diff.base_name = base_audit.profile_name;
    diff.candidate_name = candidate_audit.profile_name;
    diff.base_audit = base_audit;
    diff.candidate_audit = candidate_audit;

    const auto& b = base_audit.estimate;
    const auto& c = candidate_audit.estimate;

    diff.total_allocated_delta_bytes =
        saturating_diff(c.total_allocated_bytes, b.total_allocated_bytes);
    diff.kv_allocated_delta_bytes = saturating_diff(c.allocated_kv_bytes, b.allocated_kv_bytes);
    diff.max_batch_delta = saturating_diff(c.max_batch_size, b.max_batch_size);
    diff.max_seq_delta = saturating_diff(c.max_seq_len, b.max_seq_len);
    diff.base_swa_capped = b.max_seq_capped_by_swa;
    diff.candidate_swa_capped = c.max_seq_capped_by_swa;
    diff.tpot_delta_ms = c.tpot_lower_bound_ms - b.tpot_lower_bound_ms;
    diff.ttft_delta_ms = c.ttft_lower_bound_ms - b.ttft_lower_bound_ms;
    diff.decode_tps_delta = c.decode_tokens_per_sec_ceiling - b.decode_tokens_per_sec_ceiling;
    diff.fragmentation_delta = c.fragmentation_ratio - b.fragmentation_ratio;

    // Multiset diff by rule_id so duplicate occurrences of the same rule are tracked accurately.
    std::map<std::string, std::size_t> base_counts;
    for (const auto& f : base_audit.active_findings) {
        ++base_counts[f.rule_id];
    }
    std::map<std::string, std::size_t> cand_counts;
    for (const auto& f : candidate_audit.active_findings) {
        ++cand_counts[f.rule_id];
    }

    std::map<std::string, std::size_t> rem_base = base_counts;
    for (const auto& f : candidate_audit.active_findings) {
        auto it = rem_base.find(f.rule_id);
        if (it != rem_base.end() && it->second > 0) {
            --(it->second);
        } else {
            diff.new_findings.push_back(f);
            if (f.severity == Severity::Error) {
                ++diff.new_errors;
            } else {
                ++diff.new_warnings;
            }
        }
    }

    std::map<std::string, std::size_t> rem_cand = cand_counts;
    for (const auto& f : base_audit.active_findings) {
        auto it = rem_cand.find(f.rule_id);
        if (it != rem_cand.end() && it->second > 0) {
            --(it->second);
        } else {
            diff.resolved_findings.push_back(f);
            if (f.severity == Severity::Error) {
                ++diff.resolved_errors;
            } else {
                ++diff.resolved_warnings;
            }
        }
    }

    if (diff.new_errors > 0 || diff.new_warnings > 0) {
        diff.verdict = "regressed";
    } else if (diff.resolved_errors > 0 || diff.resolved_warnings > 0) {
        diff.verdict = "improved";
    } else {
        diff.verdict = "unchanged";
    }
    return diff;
}

int compute_audit_exit_code(const AuditResult& result, bool strict) {
    if (result.error_count > 0) {
        return 2;
    }
    if (strict && result.warning_count > 0) {
        return 2;
    }
    return 0;
}

int compute_diff_exit_code(const DiffPlanResult& diff, bool strict) {
    if (strict && diff.verdict == "regressed") {
        return 2;
    }
    return 0;
}

}  // namespace kvbg
