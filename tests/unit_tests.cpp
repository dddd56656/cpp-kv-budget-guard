#include <cmath>
#include <cstdint>
#include <iostream>
#include <limits>
#include <set>
#include <string>
#include <string_view>

#include "kvbg/auditor.hpp"
#include "kvbg/calculator.hpp"
#include "kvbg/checked_math.hpp"
#include "kvbg/demo.hpp"
#include "kvbg/json.hpp"
#include "kvbg/model.hpp"
#include "kvbg/policy.hpp"
#include "kvbg/reporter.hpp"
#include "kvbg/rules.hpp"

namespace {

int g_passed = 0;
int g_failed = 0;

void expect(bool cond, const char* msg, int line) {
    if (cond) {
        ++g_passed;
    } else {
        ++g_failed;
        std::cerr << "FAIL [line " << line << "]: " << msg << "\n";
    }
}

#define EXPECT(cond) expect((cond), #cond, __LINE__)

void expect_near(double a, double b, double tol, const char* label, int line) {
    if (std::fabs(a - b) <= tol) {
        ++g_passed;
    } else {
        ++g_failed;
        std::cerr << "FAIL [line " << line << "]: " << label << " got=" << a << " expected=" << b
                  << " tol=" << tol << "\n";
    }
}

#define EXPECT_NEAR(a, b, tol) expect_near((a), (b), (tol), #a, __LINE__)

bool has_rule(const kvbg::AuditResult& res, std::string_view id) {
    for (const auto& f : res.active_findings) {
        if (f.rule_id == id) return true;
    }
    return false;
}

bool has_suppressed(const kvbg::AuditResult& res, std::string_view id) {
    for (const auto& f : res.suppressed_findings) {
        if (f.rule_id == id) return true;
    }
    return false;
}

void test_checked_math() {
    bool ovf = false;
    EXPECT(kvbg::checked_add(10, 20, ovf) == 30 && !ovf);
    EXPECT(kvbg::checked_add(std::numeric_limits<uint64_t>::max(), 1, ovf) ==
               std::numeric_limits<uint64_t>::max() &&
           ovf);

    ovf = false;
    EXPECT(kvbg::checked_mul(0, std::numeric_limits<uint64_t>::max(), ovf) == 0 && !ovf);
    EXPECT(kvbg::checked_mul(std::numeric_limits<uint64_t>::max() / 2 + 1, 2, ovf) ==
               std::numeric_limits<uint64_t>::max() &&
           ovf);

    EXPECT(!kvbg::checked_ceil_div(10, 0).has_value());
    EXPECT(kvbg::checked_ceil_div(0, 16).value() == 0);
    EXPECT(kvbg::checked_ceil_div(1, 16).value() == 1);
    EXPECT(kvbg::checked_ceil_div(16, 16).value() == 1);
    EXPECT(kvbg::checked_ceil_div(17, 16).value() == 2);
    EXPECT(kvbg::checked_ceil_div(std::numeric_limits<uint64_t>::max(), 1).value() ==
           std::numeric_limits<uint64_t>::max());

    ovf = false;
    EXPECT(kvbg::checked_block_bytes(256, 256, 144, ovf) == 144 && !ovf);
    EXPECT(kvbg::checked_block_bytes(257, 256, 144, ovf) == 288 && !ovf);
    EXPECT(kvbg::checked_block_bytes(32, 32, 34, ovf) == 34 && !ovf);
    EXPECT(kvbg::checked_block_bytes(33, 32, 18, ovf) == 36 && !ovf);
    EXPECT(kvbg::checked_block_bytes(10, 0, 18, ovf) == std::numeric_limits<uint64_t>::max() &&
           ovf);

    EXPECT(!kvbg::naive_u32_mul_overflow({2, 64, 8, 128, 4096, 1}));
    EXPECT(kvbg::naive_u32_mul_overflow({2, 64, 8, 128, 65536, 1}));
    EXPECT(!kvbg::naive_u32_mul_overflow({0, 1000000000000ull}));
    EXPECT(kvbg::naive_i64_mul_overflow({10000000000ull, 10000000000ull}));
    EXPECT(!kvbg::naive_i64_mul_overflow({1000000000ull, 1000ull}));

    ovf = false;
    EXPECT(kvbg::exact_u64_mul({1000000000000ull, 1000000000ull}, ovf) ==
               std::numeric_limits<uint64_t>::max() &&
           ovf);
}

void test_json_parser() {
    // Valid exact 64-bit integer (> 2^53) and negative min int64.
    const auto ok1 = kvbg::parse_json(
        R"({"big": 9007199254740993, "min_i64": -9223372036854775808, "txt": "hi\n\"\\\/", "sym": "\uD83D\uDE00"})");
    EXPECT(ok1.ok);
    EXPECT(ok1.value.find("big")->u64_val == 9007199254740993ull);
    EXPECT(ok1.value.find("min_i64")->i64_val == std::numeric_limits<int64_t>::min());
    EXPECT(ok1.value.find("txt")->str_val == "hi\n\"\\/");
    EXPECT(ok1.value.find("sym")->str_val == "\xF0\x9F\x98\x80");

    // Round-trip escaping.
    kvbg::JsonValue esc_obj = kvbg::JsonValue::make_object();
    esc_obj.set("ctrl", kvbg::JsonValue::make_string(std::string("a\x01\"b\\c\nd", 8)));
    const std::string dumped = kvbg::json_stringify(esc_obj, false);
    const auto reparsed = kvbg::parse_json(dumped);
    EXPECT(reparsed.ok);
    EXPECT(reparsed.value.find("ctrl")->str_val == std::string("a\x01\"b\\c\nd", 8));

    // Rejections.
    EXPECT(!kvbg::parse_json("").ok);
    EXPECT(!kvbg::parse_json("{\"a\":1,\"a\":2}").ok);
    EXPECT(!kvbg::parse_json("{\"x\":{\"a\":1,\"a\":2}}").ok);
    EXPECT(!kvbg::parse_json("{\"a\":1} trailing").ok);
    EXPECT(!kvbg::parse_json("{\"a\":1,}").ok);
    EXPECT(!kvbg::parse_json("[1,2,]").ok);
    EXPECT(!kvbg::parse_json("01").ok);
    EXPECT(!kvbg::parse_json("1e500").ok);
    EXPECT(!kvbg::parse_json("{\"s\":\"\x07\"}").ok);
    EXPECT(!kvbg::parse_json("\"\\uD800\"").ok);
    EXPECT(!kvbg::parse_json("\"\\uDC00\"").ok);
    EXPECT(!kvbg::parse_json(std::string("\xEF\xBB\xBF{}", 5)).ok);
    EXPECT(!kvbg::parse_json(std::string("\"\xC0\xAF\"", 4)).ok);
    EXPECT(!kvbg::parse_json(std::string("\"\xFF\"", 3)).ok);

    // Nesting limit (64 allowed, 65 rejected).
    std::string depth64(64, '[');
    depth64.append(64, ']');
    EXPECT(kvbg::parse_json(depth64).ok);
    std::string depth65(65, '[');
    depth65.append(65, ']');
    EXPECT(!kvbg::parse_json(depth65).ok);

    // Size limit.
    EXPECT(!kvbg::parse_json("{\"a\":1234567890}", 8, 64).ok);
}

void test_quant_schemes_and_kv_modes() {
    EXPECT(kvbg::all_quant_schemes().size() == 11);
    EXPECT(kvbg::lookup_quant_scheme("fp32")->block_bytes == 4);
    EXPECT(kvbg::lookup_quant_scheme("q8_0")->block_elems == 32);
    EXPECT(kvbg::lookup_quant_scheme("q8_0")->block_bytes == 34);
    EXPECT(kvbg::lookup_quant_scheme("q6_k")->block_bytes == 210);
    EXPECT(kvbg::lookup_quant_scheme("q5_k")->block_bytes == 176);
    EXPECT(kvbg::lookup_quant_scheme("q4_k")->block_bytes == 144);
    EXPECT(kvbg::lookup_quant_scheme("q4_0")->block_bytes == 18);
    EXPECT(kvbg::lookup_quant_scheme("q2_k")->block_bytes == 84);
    EXPECT(!kvbg::lookup_quant_scheme("nf4_magic").has_value());

    // MHA exact sizing.
    kvbg::Profile mha;
    mha.name = "mha_test";
    mha.model.total_params = 1024;
    mha.model.active_params = 1024;
    mha.model.weight_bits = "fp16";
    mha.model.kv_bits = "fp16";
    mha.model.attention = "mha";
    mha.model.n_layers = 4;
    mha.model.kv_layers = 4;
    mha.model.n_q_heads = 8;
    mha.model.n_kv_heads = 8;
    mha.model.head_dim = 64;
    mha.workload.seq_len = 100;
    mha.workload.batch_size = 2;
    mha.workload.block_size = 16;
    mha.workload.block_metadata_bytes = 8;
    mha.hardware.memory_mode = "discrete";
    mha.hardware.total_memory_bytes = 10ull * 1024 * 1024 * 1024;
    mha.hardware.mem_bandwidth_gbps = 100.0;
    mha.hardware.peak_tflops = 10.0;

    const auto est_mha = kvbg::estimate_profile(mha);
    // 2 * 4 * 8 * 64 * 2 = 8192 B/tok; * 100 * 2 = 1638400 B logical.
    EXPECT(est_mha.kv_bytes_per_token_per_seq == 8192);
    EXPECT(est_mha.logical_kv_bytes == 1638400);
    // ceil(100/16)=7 blocks/seq * 2 = 14 blocks; 14*16*8192 = 1835008 B allocated.
    EXPECT(est_mha.blocks_per_seq == 7);
    EXPECT(est_mha.total_blocks == 14);
    EXPECT(est_mha.allocated_kv_bytes == 1835008);
    EXPECT(est_mha.wasted_kv_bytes == 1835008 - 1638400);
    EXPECT(est_mha.block_metadata_bytes == 14 * 8);
    EXPECT_NEAR(est_mha.fragmentation_ratio, 12.0 / 112.0, 1e-6);

    // MQA invalid if n_kv_heads != 1.
    kvbg::Profile bad_mqa = mha;
    bad_mqa.model.attention = "mqa";
    bad_mqa.model.n_kv_heads = 2;
    EXPECT(!kvbg::estimate_profile(bad_mqa).geometry_issues.empty());

    // MLA + hybrid recurrent state.
    kvbg::Profile mla = mha;
    mla.model.attention = "mla";
    mla.model.n_layers = 10;
    mla.model.kv_layers = 4;
    mla.model.kv_lora_rank = 512;
    mla.model.qk_rope_head_dim = 64;
    mla.model.kv_bits = "fp8";
    mla.model.recurrent_state_bytes_per_layer = 4096;
    const auto est_mla = kvbg::estimate_profile(mla);
    EXPECT(est_mla.geometry_issues.empty());
    EXPECT(est_mla.kv_bytes_per_token_per_seq == 4 * 576);
    EXPECT(est_mla.recurrent_state_bytes == 6 * 4096 * 2);

    // SWA with sink tokens.
    kvbg::Profile swa = mha;
    swa.model.attention = "swa";
    swa.model.window_size = 50;
    swa.model.sink_tokens = 4;
    swa.workload.seq_len = 200;
    swa.workload.block_size = 16;
    const auto est_swa = kvbg::estimate_profile(swa);
    EXPECT(est_swa.effective_seq_len == 54);
    EXPECT(est_swa.max_seq_capped_by_swa);
    EXPECT(est_swa.max_seq_len == 54);

    // SWA when seq_len < window_size.
    swa.workload.seq_len = 20;
    EXPECT(kvbg::estimate_profile(swa).effective_seq_len == 20);
}

void test_roofline_and_max_fit() {
    kvbg::Profile p;
    p.name = "roof_test";
    p.model.total_params = 1000000000ull;  // 1B
    p.model.active_params = 500000000ull;  // 0.5B active
    p.model.weight_bits = "fp16";          // 2 GB total, 1 GB active
    p.model.kv_bits = "fp8";               // 1 B
    p.model.attention = "gqa";
    p.model.n_layers = 10;
    p.model.kv_layers = 10;
    p.model.n_q_heads = 8;
    p.model.n_kv_heads = 2;
    p.model.head_dim = 64;  // 2 * 10 * 2 * 64 * 1 = 2560 B/tok
    p.workload.seq_len = 1024;
    p.workload.prompt_len = 1024;
    p.workload.batch_size = 1;
    p.workload.block_size = 16;
    p.workload.block_metadata_bytes = 0;
    p.hardware.memory_mode = "discrete";
    p.hardware.total_memory_bytes = 4000000000ull;  // 4 GB
    p.hardware.mem_bandwidth_gbps = 1000.0;         // 1 TB/s
    p.hardware.peak_tflops = 10.0;                  // ridge = 10 FLOP/B

    const auto est = kvbg::estimate_profile(p);
    EXPECT_NEAR(est.ridge_point_flops_per_byte, 10.0, 1e-6);
    EXPECT(est.decode_bytes_read == 1000000000ull + 2560ull * 1024ull);
    EXPECT_NEAR(est.decode_flops, 1e9, 1.0);
    EXPECT(est.decode_regime == "memory-bound");
    EXPECT(est.prefill_regime == "compute-bound");
    EXPECT_NEAR(est.decode_mem_time_ms, static_cast<double>(est.decode_bytes_read) / 1e9, 1e-4);
    EXPECT(est.max_batch_size > 100);
    EXPECT(est.max_seq_len > 100000);

    // Balanced regime check (AI == ridge = 1.0).
    p.model.active_params = 1000000000ull;
    p.hardware.mem_bandwidth_gbps = 1000.0;
    p.hardware.peak_tflops = 1.0;  // ridge = 1.0 FLOP/B
    p.workload.seq_len = 16;
    EXPECT(kvbg::estimate_profile(p).decode_regime == "balanced");
}

void test_policy_and_dates() {
    EXPECT(kvbg::is_valid_iso_date("2024-02-29"));
    EXPECT(!kvbg::is_valid_iso_date("2026-02-29"));
    EXPECT(!kvbg::is_valid_iso_date("2026-13-01"));
    EXPECT(!kvbg::is_valid_iso_date("2026-1-01"));
    EXPECT(!kvbg::is_valid_iso_date("2026-12-32"));

    const auto bad_pol = kvbg::load_policy_from_string(R"({"max_kv_share": 1.5})");
    EXPECT(!bad_pol.ok);

    const auto pol_res = kvbg::load_policy_from_string(R"({
      "suppressions": [
        {"rule_id": "KBG009", "reason": "ok", "owner": "team", "expires": "2027-01-01"},
        {"rule_id": "KBG008", "reason": "old", "owner": "team", "expires": "2025-12-31"},
        {"rule_id": "KBG007", "reason": "", "owner": "team", "expires": "2027-01-01"},
        {"rule_id": "KBG999", "reason": "bad", "owner": "team", "expires": "2027-01-01"},
        {"rule_id": "KBG011", "reason": "meta", "owner": "team", "expires": "2027-01-01"}
      ]
    })");
    EXPECT(pol_res.ok);

    kvbg::Profile p;
    p.name = "pol_test";
    p.model.total_params = 1000000000ull;
    p.model.active_params = 1000000000ull;
    p.model.weight_bits = "fp16";
    p.model.kv_bits = "fp8";
    p.model.attention = "gqa";
    p.model.n_layers = 4;
    p.model.kv_layers = 4;
    p.model.n_q_heads = 4;
    p.model.n_kv_heads = 2;
    p.model.head_dim = 64;
    p.workload.seq_len = 64;
    p.workload.batch_size = 1;
    p.workload.block_size = 16;
    p.hardware.memory_mode = "discrete";
    p.hardware.total_memory_bytes = 10ull * 1024 * 1024 * 1024;
    p.hardware.mem_bandwidth_gbps = 100.0;
    p.hardware.peak_tflops = 100.0;

    const auto audit = kvbg::audit_profile(p, pol_res.policy, "2026-12-20", "pol_test.json");
    EXPECT(has_suppressed(audit, "KBG009"));
    EXPECT(!has_rule(audit, "KBG009"));
    EXPECT(has_rule(audit, "KBG008"));  // expired suppression does not silence KBG008
    EXPECT(has_rule(audit, "KBG011"));
    EXPECT(audit.expired_suppressions == 1);
}

void test_missing_fields_and_demo_sarif_diff() {
    // Valid JSON missing required fields -> KBG012 (not fatal exit 1).
    const auto loaded = kvbg::load_profile_from_string(R"({"name": "incomplete"})");
    EXPECT(loaded.ok);
    const auto audit = kvbg::audit_profile(loaded.profile, kvbg::Policy{}, "2026-12-20", "inc.json");
    EXPECT(has_rule(audit, "KBG012"));
    EXPECT(kvbg::compute_audit_exit_code(audit, false) == 2);

    // Demo suite must pass all expectations and hit all 12 rules KBG001..KBG012.
    const auto demo = kvbg::run_demo_suite();
    EXPECT(demo.all_passed);
    EXPECT(demo.all_12_rules_hit);
    EXPECT(demo.temp_files_created == 0);
    EXPECT(demo.temp_dir_cleaned);
    EXPECT(demo.rule_hit_counts.size() == 12);

    // SARIF structure check.
    const kvbg::JsonValue sarif = kvbg::render_audit_sarif(audit);
    EXPECT(sarif.find("$schema")->str_val == "https://json.schemastore.org/sarif-2.1.0.json");
    EXPECT(sarif.find("version")->str_val == "2.1.0");
    const auto* run0 = &sarif.find("runs")->array_val[0];
    EXPECT(run0->find("tool")->find("driver")->find("rules")->array_val.size() == 12);
    EXPECT(run0->find("results")->array_val.size() == audit.active_findings.size());

    // Diff plan clean -> vuln vs vuln -> clean vs clean -> clean.
    const auto clean_loaded = kvbg::load_profile_from_string(R"({
      "name": "clean",
      "model": {"total_params": 1000000000, "weight_bits": "q4_k", "kv_bits": "q8_0",
                "attention": "gqa", "n_layers": 8, "n_q_heads": 8, "n_kv_heads": 2, "head_dim": 64},
      "workload": {"seq_len": 1024, "batch_size": 1, "block_size": 16},
      "hardware": {"memory_mode": "discrete", "total_memory_bytes": 17179869184,
                   "mem_bandwidth_gbps": 500.0, "peak_tflops": 20.0,
                   "os_reserve_bytes": 1073741824, "workspace_bytes": 536870912}
    })");
    EXPECT(clean_loaded.ok);
    const auto clean_audit =
        kvbg::audit_profile(clean_loaded.profile, kvbg::Policy{}, "2026-12-20", "clean.json");
    EXPECT(clean_audit.active_findings.empty());
    EXPECT(kvbg::compute_audit_exit_code(clean_audit, true) == 0);

    const auto reg = kvbg::diff_plans(clean_audit, audit);
    EXPECT(reg.verdict == "regressed");
    EXPECT(kvbg::compute_diff_exit_code(reg, true) == 2);
    EXPECT(kvbg::compute_diff_exit_code(reg, false) == 0);

    const auto imp = kvbg::diff_plans(audit, clean_audit);
    EXPECT(imp.verdict == "improved");
    EXPECT(kvbg::compute_diff_exit_code(imp, true) == 0);

    const auto same = kvbg::diff_plans(clean_audit, clean_audit);
    EXPECT(same.verdict == "unchanged");
    EXPECT(kvbg::compute_diff_exit_code(same, true) == 0);
}

void test_bad_json_types_fatal() {
    EXPECT(!kvbg::load_profile_from_string("[]").ok);
    EXPECT(!kvbg::load_profile_from_string(R"({"name": 123})").ok);
    EXPECT(!kvbg::load_profile_from_string(R"({"name":"x","workload":{"seq_len":-5}})").ok);
    EXPECT(!kvbg::load_profile_from_string(R"({"name":"x","workload":{"seq_len":1.5}})").ok);
    EXPECT(!kvbg::load_policy_from_string(R"({"suppressions":"nope"})").ok);
    EXPECT(!kvbg::load_policy_from_string(R"({"require_compressed_kv":"yes"})").ok);
}

}  // namespace

int main() {
    test_checked_math();
    test_json_parser();
    test_quant_schemes_and_kv_modes();
    test_roofline_and_max_fit();
    test_policy_and_dates();
    test_missing_fields_and_demo_sarif_diff();
    test_bad_json_types_fatal();

    std::cout << "kvbg_unit_tests: passed=" << g_passed << ", failed=" << g_failed << "\n";
    return g_failed == 0 ? 0 : 1;
}
