#include "kvbg/rules.hpp"

namespace kvbg {

const std::vector<RuleDefinition>& all_rules() {
    static const std::vector<RuleDefinition> kRules = {
        {"KBG001", "BudgetExceededOOM", Severity::Error,
         "Total allocated memory exceeds usable memory budget (OOM risk)."},
        {"KBG002", "IntegerOverflowRisk", Severity::Error,
         "Integer overflow detected in naive uint32_t/int64_t or exact uint64_t sizing math."},
        {"KBG003", "UnifiedMemorySafetyLimit", Severity::Error,
         "Unified-memory host OS/wired-memory safety limit violated."},
        {"KBG004", "KvCacheDominatesBudget", Severity::Warning,
         "KV cache dominates usable memory budget (>= policy threshold, default 50%)."},
        {"KBG005", "PagedBlockFragmentation", Severity::Warning,
         "PagedAttention block internal fragmentation exceeds threshold (default > 25% waste)."},
        {"KBG006", "UncompressedKvCache", Severity::Error,
         "Uncompressed KV cache (fp32/fp16/bf16) used when policy or memory pressure requires compression."},
        {"KBG007", "DecodeLatencySlaViolation", Severity::Error,
         "Decode TPOT lower bound or MoE active-expert bandwidth time exceeds target SLA."},
        {"KBG008", "StronglyMemoryBoundDecode", Severity::Warning,
         "Decode arithmetic intensity is far below hardware ridge point (memory-bandwidth bound)."},
        {"KBG009", "UndersizedReserveOrWorkspace", Severity::Warning,
         "Missing or undersized OS/driver reserve or activation workspace headroom."},
        {"KBG010", "ExtraOverheadBreaksBudget", Severity::Error,
         "Speculative draft model or LoRA/adapter overhead pushes deployment over budget or below min-batch target."},
        {"KBG011", "InvalidOrExpiredSuppression", Severity::Warning,
         "Policy suppression expired (--as-of YYYY-MM-DD) or lacks valid reason/owner/expires/rule_id."},
        {"KBG012", "InvalidGeometryOrScheme", Severity::Error,
         "Unsupported quantization/attention scheme, invalid geometry, or missing required profile fields."},
    };
    return kRules;
}

const RuleDefinition* find_rule(std::string_view rule_id) {
    for (const auto& r : all_rules()) {
        if (r.id == rule_id) {
            return &r;
        }
    }
    return nullptr;
}

std::string_view severity_to_string(Severity sev) {
    return sev == Severity::Error ? "error" : "warning";
}

}  // namespace kvbg
