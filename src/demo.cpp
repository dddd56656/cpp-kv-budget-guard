#include "kvbg/demo.hpp"

#include <map>
#include <set>
#include <sstream>

#include "kvbg/auditor.hpp"
#include "kvbg/model.hpp"
#include "kvbg/policy.hpp"
#include "kvbg/reporter.hpp"
#include "kvbg/rules.hpp"

namespace kvbg {

namespace {

const char* kCleanUnified36Gb = R"({
  "name": "unified_36gb_gqa_q4",
  "description": "Synthetic 32B-class GQA Q4_K + Q8_0 KV profile on a 36 GiB unified-memory host",
  "model": {
    "total_params": 32000000000,
    "active_params": 32000000000,
    "weight_bits": "q4_k",
    "kv_bits": "q8_0",
    "attention": "gqa",
    "n_layers": 64,
    "kv_layers": 64,
    "n_q_heads": 40,
    "n_kv_heads": 8,
    "head_dim": 128
  },
  "workload": {
    "seq_len": 4096,
    "prompt_len": 2048,
    "batch_size": 1,
    "block_size": 16,
    "block_metadata_bytes": 16,
    "min_batch_size": 1,
    "target_tpot_ms": 150.0
  },
  "hardware": {
    "memory_mode": "unified",
    "total_memory_bytes": 38654705664,
    "unified_usable_ratio": 0.75,
    "mem_bandwidth_gbps": 150.0,
    "peak_tflops": 14.0,
    "os_reserve_bytes": 2147483648,
    "workspace_bytes": 1073741824
  }
})";

const char* kCleanMlaHybrid = R"({
  "name": "mla_hybrid_fp8",
  "description": "Synthetic 60B/8B MoE hybrid MLA + recurrent-layer FP8 profile on an 80 GiB discrete GPU",
  "model": {
    "total_params": 60000000000,
    "active_params": 8000000000,
    "weight_bits": "fp8",
    "kv_bits": "fp8",
    "attention": "mla",
    "n_layers": 40,
    "kv_layers": 12,
    "n_q_heads": 32,
    "n_kv_heads": 32,
    "head_dim": 128,
    "kv_lora_rank": 512,
    "qk_rope_head_dim": 64,
    "recurrent_state_bytes_per_layer": 1048576,
    "total_experts": 64,
    "active_experts": 8
  },
  "workload": {
    "seq_len": 16384,
    "prompt_len": 4096,
    "batch_size": 8,
    "block_size": 32,
    "block_metadata_bytes": 32,
    "min_batch_size": 4,
    "target_tpot_ms": 15.0
  },
  "hardware": {
    "memory_mode": "discrete",
    "total_memory_bytes": 85899345920,
    "mem_bandwidth_gbps": 2000.0,
    "peak_tflops": 312.0,
    "os_reserve_bytes": 1073741824,
    "workspace_bytes": 2147483648
  }
})";

const char* kAdvUnifiedOom = R"({
  "name": "adv_unified_oom_uncompressed",
  "model": {
    "total_params": 14000000000,
    "active_params": 14000000000,
    "weight_bits": "fp16",
    "kv_bits": "fp16",
    "attention": "mha",
    "n_layers": 40,
    "n_q_heads": 40,
    "n_kv_heads": 40,
    "head_dim": 128
  },
  "workload": {
    "seq_len": 20480,
    "batch_size": 1,
    "block_size": 128,
    "block_metadata_bytes": 16,
    "target_tpot_ms": 50.0
  },
  "hardware": {
    "memory_mode": "unified",
    "total_memory_bytes": 38654705664,
    "unified_usable_ratio": 0.75,
    "mem_bandwidth_gbps": 150.0,
    "peak_tflops": 14.0,
    "os_reserve_bytes": 2147483648,
    "workspace_bytes": 1073741824
  }
})";

const char* kAdvPagedSlaMoeDraft = R"({
  "name": "adv_paged_sla_moe_draft",
  "model": {
    "total_params": 12000000000,
    "active_params": 6000000000,
    "weight_bits": "fp16",
    "kv_bits": "fp16",
    "attention": "gqa",
    "n_layers": 32,
    "n_q_heads": 32,
    "n_kv_heads": 8,
    "head_dim": 128,
    "total_experts": 16,
    "active_experts": 4
  },
  "workload": {
    "seq_len": 130,
    "batch_size": 1,
    "block_size": 128,
    "block_metadata_bytes": 16,
    "min_batch_size": 1,
    "target_tpot_ms": 5.0
  },
  "hardware": {
    "memory_mode": "discrete",
    "total_memory_bytes": 25769803776,
    "mem_bandwidth_gbps": 1008.0,
    "peak_tflops": 330.0,
    "os_reserve_bytes": 0,
    "workspace_bytes": 0
  },
  "extras": {
    "draft_params": 1500000000,
    "draft_weight_bits": "fp16",
    "adapter_bytes": 536870912,
    "adapter_count": 2
  }
})";

const char* kAdvOverflowAndGeometry = R"({
  "name": "adv_overflow_and_geometry",
  "model": {
    "total_params": 7000000000,
    "active_params": 9000000000,
    "weight_bits": "bogus_q9",
    "kv_bits": "fp16",
    "attention": "gqa",
    "n_layers": 32,
    "kv_layers": 40,
    "n_q_heads": 8,
    "n_kv_heads": 16,
    "head_dim": 128,
    "total_experts": 8,
    "active_experts": 16
  },
  "workload": {
    "seq_len": 1000000000000,
    "batch_size": 1000000000,
    "block_size": 16
  },
  "hardware": {
    "memory_mode": "discrete",
    "total_memory_bytes": 25769803776,
    "mem_bandwidth_gbps": 1000.0,
    "peak_tflops": 200.0,
    "os_reserve_bytes": 1073741824,
    "workspace_bytes": 536870912
  }
})";

const char* kDemoPolicy = R"({
  "max_kv_share": 0.50,
  "max_fragmentation": 0.25,
  "require_compressed_kv": false,
  "min_ridge_ratio": 0.02,
  "suppressions": [
    {
      "rule_id": "KBG005",
      "reason": "Demo active suppression for fragmentation",
      "owner": "demo-team",
      "expires": "2027-12-31"
    },
    {
      "rule_id": "KBG004",
      "reason": "Demo expired suppression",
      "owner": "demo-team",
      "expires": "2026-01-01"
    }
  ]
})";

DemoScenarioSummary run_one(const std::string& id,
                            const std::string& desc,
                            const char* json_text,
                            const Policy& policy,
                            const std::string& as_of,
                            bool expect_clean,
                            std::map<std::string, std::size_t>& hit_counts) {
    DemoScenarioSummary sum;
    sum.id = id;
    sum.description = desc;
    sum.expected_clean = expect_clean;

    const auto loaded = load_profile_from_string(json_text);
    if (!loaded.ok) {
        sum.passed = false;
        return sum;
    }
    const auto audit = audit_profile(loaded.profile, policy, as_of, id + ".json");
    sum.active_findings = audit.active_findings.size();
    sum.suppressed_findings = audit.suppressed_findings.size();
    std::set<std::string> unique_rules;
    for (const auto& f : audit.active_findings) {
        unique_rules.insert(f.rule_id);
        ++hit_counts[f.rule_id];
    }
    for (const auto& rid : unique_rules) {
        sum.rules_hit.push_back(rid);
    }
    sum.passed = expect_clean ? (audit.active_findings.empty()) : (!audit.active_findings.empty());
    return sum;
}

}  // namespace

DemoResult run_demo_suite() {
    DemoResult out;
    out.temp_files_created = 0;
    out.temp_dir_cleaned = true;

    std::map<std::string, std::size_t> hit_counts;
    for (const auto& r : all_rules()) {
        hit_counts[std::string(r.id)] = 0;
    }

    const Policy default_policy;
    const auto demo_policy_res = load_policy_from_string(kDemoPolicy);
    const std::string as_of = "2026-12-20";

    out.scenarios.push_back(run_one(
        "clean_unified_36gb",
        "Clean 36 GiB unified-memory GQA Q4_K + Q8_0 KV profile",
        kCleanUnified36Gb, default_policy, as_of, true, hit_counts));
    out.scenarios.push_back(run_one(
        "clean_mla_hybrid_fp8",
        "Clean 80 GiB discrete hybrid MLA + recurrent-layer FP8 MoE profile",
        kCleanMlaHybrid, default_policy, as_of, true, hit_counts));
    out.scenarios.push_back(run_one(
        "adv_unified_oom_uncompressed",
        "Unified OOM + u32 KV overflow + uncompressed KV + high KV share",
        kAdvUnifiedOom, default_policy, as_of, false, hit_counts));
    out.scenarios.push_back(run_one(
        "adv_paged_sla_moe_draft",
        "Paged fragmentation + MoE SLA miss + low AI + zero reserve + draft/adapter OOM",
        kAdvPagedSlaMoeDraft, default_policy, as_of, false, hit_counts));
    out.scenarios.push_back(run_one(
        "adv_overflow_and_geometry",
        "Exact u64/i64/u32 overflow + invalid geometry + expired policy suppression",
        kAdvOverflowAndGeometry, demo_policy_res.ok ? demo_policy_res.policy : default_policy,
        as_of, false, hit_counts));

    // Re-run adv_paged_sla_moe_draft without suppression check (already counted KBG005 above).
    bool all_ok = demo_policy_res.ok;
    for (const auto& s : out.scenarios) {
        if (!s.passed) {
            all_ok = false;
        }
    }

    bool all_12 = true;
    for (const auto& r : all_rules()) {
        const std::string rid(r.id);
        const std::size_t c = hit_counts[rid];
        out.rule_hit_counts.emplace_back(rid, c);
        if (c == 0) {
            all_12 = false;
        }
    }
    out.all_12_rules_hit = all_12;
    out.all_passed = all_ok && all_12;
    return out;
}

std::string render_demo_text(const DemoResult& demo) {
    std::ostringstream oss;
    oss << "kvbg " << kVersion << " demo: all_passed=" << (demo.all_passed ? "true" : "false")
        << ", all_12_rules_hit=" << (demo.all_12_rules_hit ? "true" : "false")
        << ", temp_files_created=" << demo.temp_files_created
        << ", temp_dir_cleaned=" << (demo.temp_dir_cleaned ? "true" : "false") << "\n";
    for (const auto& s : demo.scenarios) {
        oss << "  [" << (s.passed ? "PASS" : "FAIL") << "] " << s.id
            << " (active=" << s.active_findings << ", suppressed=" << s.suppressed_findings
            << "): ";
        for (std::size_t i = 0; i < s.rules_hit.size(); ++i) {
            oss << (i == 0 ? "" : ",") << s.rules_hit[i];
        }
        oss << "\n";
    }
    oss << "Rule coverage:\n";
    for (const auto& kv : demo.rule_hit_counts) {
        oss << "  " << kv.first << "=" << kv.second << "\n";
    }
    return oss.str();
}

JsonValue render_demo_json(const DemoResult& demo) {
    JsonValue root = JsonValue::make_object();
    root.set("tool", JsonValue::make_string(kToolName));
    root.set("version", JsonValue::make_string(kVersion));
    root.set("all_passed", JsonValue::make_bool(demo.all_passed));
    root.set("all_12_rules_hit", JsonValue::make_bool(demo.all_12_rules_hit));
    root.set("temp_files_created", JsonValue::make_uint(demo.temp_files_created));
    root.set("temp_dir_cleaned", JsonValue::make_bool(demo.temp_dir_cleaned));

    JsonValue sc = JsonValue::make_array();
    for (const auto& s : demo.scenarios) {
        JsonValue item = JsonValue::make_object();
        item.set("id", JsonValue::make_string(s.id));
        item.set("description", JsonValue::make_string(s.description));
        item.set("expected_clean", JsonValue::make_bool(s.expected_clean));
        item.set("passed", JsonValue::make_bool(s.passed));
        item.set("active_findings", JsonValue::make_uint(s.active_findings));
        item.set("suppressed_findings", JsonValue::make_uint(s.suppressed_findings));
        JsonValue rh = JsonValue::make_array();
        for (const auto& rid : s.rules_hit) {
            rh.push_back(JsonValue::make_string(rid));
        }
        item.set("rules_hit", std::move(rh));
        sc.push_back(std::move(item));
    }
    root.set("scenarios", std::move(sc));

    JsonValue rc = JsonValue::make_object();
    for (const auto& kv : demo.rule_hit_counts) {
        rc.set(kv.first, JsonValue::make_uint(kv.second));
    }
    root.set("rule_hit_counts", std::move(rc));
    return root;
}

}  // namespace kvbg
