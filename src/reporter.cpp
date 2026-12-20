#include "kvbg/reporter.hpp"

#include <iomanip>
#include <sstream>

namespace kvbg {

namespace {

std::string fmt_mib(uint64_t bytes) {
    std::ostringstream oss;
    oss << std::fixed << std::setprecision(2) << (static_cast<double>(bytes) / (1024.0 * 1024.0))
        << " MiB";
    return oss.str();
}

std::string fmt_signed_mib(int64_t bytes) {
    std::ostringstream oss;
    oss << std::showpos << std::fixed << std::setprecision(2)
        << (static_cast<double>(bytes) / (1024.0 * 1024.0)) << " MiB";
    return oss.str();
}

std::string fmt_pct(double ratio) {
    std::ostringstream oss;
    oss << std::fixed << std::setprecision(2) << (ratio * 100.0) << "%";
    return oss.str();
}

std::string fmt_f(double v, int prec = 2) {
    std::ostringstream oss;
    oss << std::fixed << std::setprecision(prec) << v;
    return oss.str();
}

std::string fmt_signed_f(double v, int prec = 2) {
    std::ostringstream oss;
    oss << std::showpos << std::fixed << std::setprecision(prec) << v;
    return oss.str();
}

JsonValue estimate_to_json(const EstimateReport& est) {
    JsonValue obj = JsonValue::make_object();

    JsonValue mem = JsonValue::make_object();
    mem.set("weight_bytes", JsonValue::make_uint(est.weight_bytes));
    mem.set("active_weight_bytes", JsonValue::make_uint(est.active_weight_bytes));
    mem.set("effective_seq_len", JsonValue::make_uint(est.effective_seq_len));
    mem.set("kv_bytes_per_token_per_seq", JsonValue::make_uint(est.kv_bytes_per_token_per_seq));
    mem.set("logical_kv_bytes", JsonValue::make_uint(est.logical_kv_bytes));
    mem.set("blocks_per_seq", JsonValue::make_uint(est.blocks_per_seq));
    mem.set("total_blocks", JsonValue::make_uint(est.total_blocks));
    mem.set("allocated_kv_bytes", JsonValue::make_uint(est.allocated_kv_bytes));
    mem.set("wasted_kv_bytes", JsonValue::make_uint(est.wasted_kv_bytes));
    mem.set("block_metadata_bytes", JsonValue::make_uint(est.block_metadata_bytes));
    mem.set("fragmentation_ratio", JsonValue::make_double(est.fragmentation_ratio));
    mem.set("recurrent_state_bytes", JsonValue::make_uint(est.recurrent_state_bytes));
    mem.set("draft_weight_bytes", JsonValue::make_uint(est.draft_weight_bytes));
    mem.set("draft_kv_bytes", JsonValue::make_uint(est.draft_kv_bytes));
    mem.set("adapter_total_bytes", JsonValue::make_uint(est.adapter_total_bytes));
    mem.set("workspace_bytes", JsonValue::make_uint(est.workspace_bytes));
    mem.set("os_reserve_bytes", JsonValue::make_uint(est.os_reserve_bytes));
    mem.set("base_allocated_bytes", JsonValue::make_uint(est.base_allocated_bytes));
    mem.set("overhead_extra_bytes", JsonValue::make_uint(est.overhead_extra_bytes));
    mem.set("total_allocated_bytes", JsonValue::make_uint(est.total_allocated_bytes));
    mem.set("usable_memory_bytes", JsonValue::make_uint(est.usable_memory_bytes));
    mem.set("headroom_bytes", JsonValue::make_uint(est.headroom_bytes));
    mem.set("kv_share_of_usable", JsonValue::make_double(est.kv_share_of_usable));
    obj.set("memory", std::move(mem));

    JsonValue fit = JsonValue::make_object();
    fit.set("max_batch_size", JsonValue::make_uint(est.max_batch_size));
    fit.set("max_batch_without_extras", JsonValue::make_uint(est.max_batch_without_extras));
    fit.set("max_seq_len", JsonValue::make_uint(est.max_seq_len));
    fit.set("max_seq_capped_by_swa", JsonValue::make_bool(est.max_seq_capped_by_swa));
    obj.set("max_fit", std::move(fit));

    JsonValue roof = JsonValue::make_object();
    roof.set("note",
             JsonValue::make_string(
                 "Theoretical analytical Roofline lower bounds; not hardware benchmark measurements."));
    roof.set("ridge_point_flops_per_byte", JsonValue::make_double(est.ridge_point_flops_per_byte));
    roof.set("decode_bytes_read", JsonValue::make_uint(est.decode_bytes_read));
    roof.set("decode_flops", JsonValue::make_double(est.decode_flops));
    roof.set("decode_arithmetic_intensity", JsonValue::make_double(est.decode_arithmetic_intensity));
    roof.set("decode_mem_time_ms", JsonValue::make_double(est.decode_mem_time_ms));
    roof.set("decode_compute_time_ms", JsonValue::make_double(est.decode_compute_time_ms));
    roof.set("tpot_lower_bound_ms", JsonValue::make_double(est.tpot_lower_bound_ms));
    roof.set("decode_tokens_per_sec_ceiling",
             JsonValue::make_double(est.decode_tokens_per_sec_ceiling));
    roof.set("decode_regime", JsonValue::make_string(est.decode_regime));
    roof.set("prefill_bytes_read", JsonValue::make_uint(est.prefill_bytes_read));
    roof.set("prefill_flops", JsonValue::make_double(est.prefill_flops));
    roof.set("prefill_arithmetic_intensity",
             JsonValue::make_double(est.prefill_arithmetic_intensity));
    roof.set("prefill_mem_time_ms", JsonValue::make_double(est.prefill_mem_time_ms));
    roof.set("prefill_compute_time_ms", JsonValue::make_double(est.prefill_compute_time_ms));
    roof.set("ttft_lower_bound_ms", JsonValue::make_double(est.ttft_lower_bound_ms));
    roof.set("prefill_regime", JsonValue::make_string(est.prefill_regime));
    obj.set("roofline", std::move(roof));

    JsonValue ovf = JsonValue::make_object();
    ovf.set("u32_overflow", JsonValue::make_bool(est.u32_overflow));
    ovf.set("i64_overflow", JsonValue::make_bool(est.i64_overflow));
    ovf.set("u64_overflow", JsonValue::make_bool(est.u64_overflow));
    JsonValue events = JsonValue::make_array();
    for (const auto& e : est.overflow_events) {
        events.push_back(JsonValue::make_string(e));
    }
    ovf.set("events", std::move(events));
    obj.set("overflow", std::move(ovf));

    return obj;
}

JsonValue finding_to_json(const Finding& f) {
    JsonValue obj = JsonValue::make_object();
    obj.set("rule_id", JsonValue::make_string(f.rule_id));
    obj.set("severity", JsonValue::make_string(std::string(severity_to_string(f.severity))));
    obj.set("message", JsonValue::make_string(f.message));
    obj.set("uri", JsonValue::make_string(f.uri));
    obj.set("suppressed", JsonValue::make_bool(f.suppressed));
    if (f.suppressed) {
        obj.set("suppression_reason", JsonValue::make_string(f.suppression_reason));
        obj.set("suppression_owner", JsonValue::make_string(f.suppression_owner));
        obj.set("suppression_expires", JsonValue::make_string(f.suppression_expires));
    }
    return obj;
}

}  // namespace

std::string render_rules_text() {
    std::ostringstream oss;
    oss << kToolName << " " << kVersion << " rules (" << all_rules().size() << "):\n";
    for (const auto& r : all_rules()) {
        oss << "  " << r.id << " [" << severity_to_string(r.severity) << "] " << r.name << ": "
            << r.summary << "\n";
    }
    return oss.str();
}

JsonValue render_rules_json() {
    JsonValue root = JsonValue::make_object();
    root.set("tool", JsonValue::make_string(kToolName));
    root.set("version", JsonValue::make_string(kVersion));
    JsonValue arr = JsonValue::make_array();
    for (const auto& r : all_rules()) {
        JsonValue item = JsonValue::make_object();
        item.set("id", JsonValue::make_string(std::string(r.id)));
        item.set("name", JsonValue::make_string(std::string(r.name)));
        item.set("severity", JsonValue::make_string(std::string(severity_to_string(r.severity))));
        item.set("summary", JsonValue::make_string(std::string(r.summary)));
        arr.push_back(std::move(item));
    }
    root.set("rules", std::move(arr));
    return root;
}

std::string render_estimate_text(const Profile& profile, const EstimateReport& est) {
    std::ostringstream oss;
    oss << "Profile: " << (profile.name.empty() ? "<unnamed>" : profile.name) << "\n";
    oss << "Memory Breakdown (exact uint64_t sizing):\n";
    oss << "  weights:          " << fmt_mib(est.weight_bytes)
        << " (active/decode: " << fmt_mib(est.active_weight_bytes) << ")\n";
    oss << "  kv_logical:       " << fmt_mib(est.logical_kv_bytes)
        << " (eff_seq=" << est.effective_seq_len << ")\n";
    oss << "  kv_allocated:     " << fmt_mib(est.allocated_kv_bytes)
        << " (blocks=" << est.total_blocks << ", wasted=" << fmt_mib(est.wasted_kv_bytes)
        << ", frag=" << fmt_pct(est.fragmentation_ratio) << ")\n";
    oss << "  block_metadata:   " << fmt_mib(est.block_metadata_bytes) << "\n";
    oss << "  recurrent_state:  " << fmt_mib(est.recurrent_state_bytes) << "\n";
    oss << "  draft_weights/kv: " << fmt_mib(est.draft_weight_bytes) << " / "
        << fmt_mib(est.draft_kv_bytes) << "\n";
    oss << "  adapters:         " << fmt_mib(est.adapter_total_bytes) << "\n";
    oss << "  workspace/os:     " << fmt_mib(est.workspace_bytes) << " / "
        << fmt_mib(est.os_reserve_bytes) << "\n";
    oss << "  total_allocated:  " << fmt_mib(est.total_allocated_bytes)
        << " / usable " << fmt_mib(est.usable_memory_bytes)
        << " (headroom: " << fmt_mib(est.headroom_bytes)
        << ", kv_share: " << fmt_pct(est.kv_share_of_usable) << ")\n";
    oss << "Max-Fit Solver:\n";
    oss << "  max_batch_size:   " << est.max_batch_size
        << " (without extras: " << est.max_batch_without_extras << ")\n";
    oss << "  max_seq_len:      " << est.max_seq_len
        << (est.max_seq_capped_by_swa ? " (SWA window cap; KV memory constant beyond cap)\n" : "\n");
    oss << "Analytical Roofline Lower Bounds (NOT hardware benchmarks):\n";
    oss << "  ridge_point:      " << fmt_f(est.ridge_point_flops_per_byte) << " FLOP/B\n";
    oss << "  decode:           AI=" << fmt_f(est.decode_arithmetic_intensity)
        << " FLOP/B [" << est.decode_regime << "], TPOT>="
        << fmt_f(est.tpot_lower_bound_ms) << " ms, ceiling<="
        << fmt_f(est.decode_tokens_per_sec_ceiling) << " tok/s\n";
    oss << "  prefill:          AI=" << fmt_f(est.prefill_arithmetic_intensity)
        << " FLOP/B [" << est.prefill_regime << "], TTFT>="
        << fmt_f(est.ttft_lower_bound_ms) << " ms\n";
    if (est.u32_overflow || est.i64_overflow || est.u64_overflow) {
        oss << "Overflow Alerts:\n";
        for (const auto& ev : est.overflow_events) {
            oss << "  - " << ev << "\n";
        }
    }
    return oss.str();
}

JsonValue render_estimate_json(const Profile& profile, const EstimateReport& est) {
    JsonValue root = JsonValue::make_object();
    root.set("tool", JsonValue::make_string(kToolName));
    root.set("version", JsonValue::make_string(kVersion));
    root.set("profile", JsonValue::make_string(profile.name.empty() ? "<unnamed>" : profile.name));
    JsonValue est_json = estimate_to_json(est);
    for (auto& kv : est_json.object_val) {
        root.set(kv.first, std::move(kv.second));
    }
    return root;
}

std::string render_audit_text(const AuditResult& result) {
    std::ostringstream oss;
    oss << "Audit: " << result.profile_name << " (as-of " << result.as_of_date << ")\n";
    oss << "Summary: active=" << result.active_findings.size()
        << " (error=" << result.error_count << ", warning=" << result.warning_count << ")"
        << ", suppressed=" << result.suppressed_findings.size()
        << ", expired_suppressions=" << result.expired_suppressions << "\n";
    oss << "Memory: " << fmt_mib(result.estimate.total_allocated_bytes) << " / "
        << fmt_mib(result.estimate.usable_memory_bytes)
        << " (kv_share=" << fmt_pct(result.estimate.kv_share_of_usable)
        << ", frag=" << fmt_pct(result.estimate.fragmentation_ratio) << ")\n";
    oss << "Roofline (theoretical lower bound): TPOT>="
        << fmt_f(result.estimate.tpot_lower_bound_ms) << " ms ["
        << result.estimate.decode_regime << "], TTFT>="
        << fmt_f(result.estimate.ttft_lower_bound_ms) << " ms ["
        << result.estimate.prefill_regime << "]\n";
    for (const auto& f : result.active_findings) {
        oss << "  [" << severity_to_string(f.severity) << "] " << f.rule_id << ": " << f.message
            << "\n";
    }
    for (const auto& f : result.suppressed_findings) {
        oss << "  [suppressed:" << f.suppression_owner << " until " << f.suppression_expires << "] "
            << f.rule_id << ": " << f.message << "\n";
    }
    return oss.str();
}

JsonValue render_audit_json(const AuditResult& result) {
    JsonValue root = JsonValue::make_object();
    root.set("tool", JsonValue::make_string(kToolName));
    root.set("version", JsonValue::make_string(kVersion));
    root.set("profile", JsonValue::make_string(result.profile_name));
    root.set("artifact_uri", JsonValue::make_string(result.artifact_uri));
    root.set("as_of", JsonValue::make_string(result.as_of_date));
    root.set("policy_loaded", JsonValue::make_bool(result.policy_loaded));

    JsonValue summary = JsonValue::make_object();
    summary.set("total_active", JsonValue::make_uint(result.active_findings.size()));
    summary.set("error_count", JsonValue::make_uint(result.error_count));
    summary.set("warning_count", JsonValue::make_uint(result.warning_count));
    summary.set("suppressed_count", JsonValue::make_uint(result.suppressed_findings.size()));
    summary.set("expired_suppressions", JsonValue::make_uint(result.expired_suppressions));
    root.set("summary", std::move(summary));

    root.set("estimate", estimate_to_json(result.estimate));

    JsonValue active = JsonValue::make_array();
    for (const auto& f : result.active_findings) {
        active.push_back(finding_to_json(f));
    }
    root.set("findings", std::move(active));

    JsonValue suppressed = JsonValue::make_array();
    for (const auto& f : result.suppressed_findings) {
        suppressed.push_back(finding_to_json(f));
    }
    root.set("suppressed", std::move(suppressed));
    return root;
}

JsonValue render_audit_sarif(const AuditResult& result) {
    JsonValue root = JsonValue::make_object();
    root.set("$schema", JsonValue::make_string(kSarifSchema));
    root.set("version", JsonValue::make_string("2.1.0"));

    JsonValue driver = JsonValue::make_object();
    driver.set("name", JsonValue::make_string(kToolName));
    driver.set("version", JsonValue::make_string(kVersion));
    driver.set("informationUri",
               JsonValue::make_string("https://github.com/dddd56656/cpp-kv-budget-guard"));

    JsonValue rules = JsonValue::make_array();
    for (const auto& r : all_rules()) {
        JsonValue ro = JsonValue::make_object();
        ro.set("id", JsonValue::make_string(std::string(r.id)));
        ro.set("name", JsonValue::make_string(std::string(r.name)));
        JsonValue sd = JsonValue::make_object();
        sd.set("text", JsonValue::make_string(std::string(r.summary)));
        ro.set("shortDescription", std::move(sd));
        JsonValue dc = JsonValue::make_object();
        dc.set("level", JsonValue::make_string(std::string(severity_to_string(r.severity))));
        ro.set("defaultConfiguration", std::move(dc));
        rules.push_back(std::move(ro));
    }
    driver.set("rules", std::move(rules));

    JsonValue tool = JsonValue::make_object();
    tool.set("driver", std::move(driver));

    JsonValue results = JsonValue::make_array();
    for (const auto& f : result.active_findings) {
        JsonValue item = JsonValue::make_object();
        item.set("ruleId", JsonValue::make_string(f.rule_id));
        item.set("level", JsonValue::make_string(std::string(severity_to_string(f.severity))));
        JsonValue msg = JsonValue::make_object();
        msg.set("text", JsonValue::make_string(f.message));
        item.set("message", std::move(msg));

        JsonValue loc = JsonValue::make_object();
        JsonValue pl = JsonValue::make_object();
        JsonValue al = JsonValue::make_object();
        al.set("uri", JsonValue::make_string(f.uri));
        pl.set("artifactLocation", std::move(al));
        loc.set("physicalLocation", std::move(pl));
        JsonValue locs = JsonValue::make_array();
        locs.push_back(std::move(loc));
        item.set("locations", std::move(locs));
        results.push_back(std::move(item));
    }

    JsonValue props = JsonValue::make_object();
    props.set("profile", JsonValue::make_string(result.profile_name));
    props.set("asOf", JsonValue::make_string(result.as_of_date));
    props.set("suppressedCount", JsonValue::make_uint(result.suppressed_findings.size()));
    props.set("expiredSuppressions", JsonValue::make_uint(result.expired_suppressions));
    props.set("analyticalLowerBoundOnly", JsonValue::make_bool(true));

    JsonValue run = JsonValue::make_object();
    run.set("tool", std::move(tool));
    run.set("results", std::move(results));
    run.set("properties", std::move(props));

    JsonValue runs = JsonValue::make_array();
    runs.push_back(std::move(run));
    root.set("runs", std::move(runs));
    return root;
}

std::string render_audit_markdown(const AuditResult& result) {
    const auto& est = result.estimate;
    std::ostringstream oss;
    oss << "# kvbg 审计报告: " << result.profile_name << "\n\n";
    oss << "> 注意：Roofline 延迟与吞吐仅为**理论解析下界**，不是实机硬件基准测试数据。\n\n";
    oss << "| 指标 | 数值 |\n|---|---|\n";
    oss << "| 审计日期 (`--as-of`) | `" << result.as_of_date << "` |\n";
    oss << "| 活跃告警 | " << result.active_findings.size() << " (error: " << result.error_count
        << ", warning: " << result.warning_count << ") |\n";
    oss << "| 已豁免 / 过期豁免 | " << result.suppressed_findings.size() << " / "
        << result.expired_suppressions << " |\n";
    oss << "| 总分配 / 可用预算 | " << fmt_mib(est.total_allocated_bytes) << " / "
        << fmt_mib(est.usable_memory_bytes) << " |\n";
    oss << "| KV 占比 / 分块碎片率 | " << fmt_pct(est.kv_share_of_usable) << " / "
        << fmt_pct(est.fragmentation_ratio) << " |\n";
    oss << "| 最大批次 / 最大上下文 | " << est.max_batch_size << " / " << est.max_seq_len
        << (est.max_seq_capped_by_swa ? " (SWA 窗口上限)" : "") << " |\n";
    oss << "| 理论 TPOT 下界 / 上限吞吐 | " << fmt_f(est.tpot_lower_bound_ms) << " ms ("
        << est.decode_regime << ") / " << fmt_f(est.decode_tokens_per_sec_ceiling) << " tok/s |\n";
    oss << "| 理论 TTFT 下界 | " << fmt_f(est.ttft_lower_bound_ms) << " ms ("
        << est.prefill_regime << ") |\n\n";

    oss << "## 规则命中明细\n\n";
    if (result.active_findings.empty()) {
        oss << "无活跃违规项。\n";
    } else {
        oss << "| 规则 | 级别 | 说明 |\n|---|---|---|\n";
        for (const auto& f : result.active_findings) {
            oss << "| `" << f.rule_id << "` | `" << severity_to_string(f.severity) << "` | "
                << f.message << " |\n";
        }
    }
    if (!result.suppressed_findings.empty()) {
        oss << "\n## 生效中的豁免\n\n";
        for (const auto& f : result.suppressed_findings) {
            oss << "- `" << f.rule_id << "` (owner: `" << f.suppression_owner << "`, expires: `"
                << f.suppression_expires << "`): " << f.suppression_reason << "\n";
        }
    }
    return oss.str();
}

std::string render_diff_text(const DiffPlanResult& diff) {
    std::ostringstream oss;
    oss << "Diff Plan: " << diff.base_name << " -> " << diff.candidate_name
        << " [verdict=" << diff.verdict << "]\n";
    oss << "  total_allocated_delta: " << fmt_signed_mib(diff.total_allocated_delta_bytes) << "\n";
    oss << "  kv_allocated_delta:    " << fmt_signed_mib(diff.kv_allocated_delta_bytes) << "\n";
    oss << "  max_batch_delta:       " << std::showpos << diff.max_batch_delta << std::noshowpos
        << "\n";
    oss << "  max_seq_delta:         " << std::showpos << diff.max_seq_delta << std::noshowpos
        << "\n";
    oss << "  tpot_delta_ms:         " << fmt_signed_f(diff.tpot_delta_ms) << " ms\n";
    oss << "  ttft_delta_ms:         " << fmt_signed_f(diff.ttft_delta_ms) << " ms\n";
    oss << "  decode_tps_delta:      " << fmt_signed_f(diff.decode_tps_delta) << " tok/s\n";
    oss << "  fragmentation_delta:   " << fmt_signed_f(diff.fragmentation_delta * 100.0)
        << " pp\n";
    oss << "  new_findings:          " << diff.new_findings.size()
        << " (error=" << diff.new_errors << ", warning=" << diff.new_warnings << ")\n";
    oss << "  resolved_findings:     " << diff.resolved_findings.size()
        << " (error=" << diff.resolved_errors << ", warning=" << diff.resolved_warnings << ")\n";
    return oss.str();
}

JsonValue render_diff_json(const DiffPlanResult& diff) {
    JsonValue root = JsonValue::make_object();
    root.set("tool", JsonValue::make_string(kToolName));
    root.set("version", JsonValue::make_string(kVersion));
    root.set("base", JsonValue::make_string(diff.base_name));
    root.set("candidate", JsonValue::make_string(diff.candidate_name));
    root.set("verdict", JsonValue::make_string(diff.verdict));

    JsonValue deltas = JsonValue::make_object();
    deltas.set("total_allocated_delta_bytes",
               JsonValue::make_int(diff.total_allocated_delta_bytes));
    deltas.set("kv_allocated_delta_bytes", JsonValue::make_int(diff.kv_allocated_delta_bytes));
    deltas.set("max_batch_delta", JsonValue::make_int(diff.max_batch_delta));
    deltas.set("max_seq_delta", JsonValue::make_int(diff.max_seq_delta));
    deltas.set("base_swa_capped", JsonValue::make_bool(diff.base_swa_capped));
    deltas.set("candidate_swa_capped", JsonValue::make_bool(diff.candidate_swa_capped));
    deltas.set("tpot_delta_ms", JsonValue::make_double(diff.tpot_delta_ms));
    deltas.set("ttft_delta_ms", JsonValue::make_double(diff.ttft_delta_ms));
    deltas.set("decode_tps_delta", JsonValue::make_double(diff.decode_tps_delta));
    deltas.set("fragmentation_delta", JsonValue::make_double(diff.fragmentation_delta));
    root.set("deltas", std::move(deltas));

    JsonValue nf = JsonValue::make_array();
    for (const auto& f : diff.new_findings) {
        nf.push_back(finding_to_json(f));
    }
    root.set("new_findings", std::move(nf));

    JsonValue rf = JsonValue::make_array();
    for (const auto& f : diff.resolved_findings) {
        rf.push_back(finding_to_json(f));
    }
    root.set("resolved_findings", std::move(rf));
    root.set("new_errors", JsonValue::make_uint(diff.new_errors));
    root.set("new_warnings", JsonValue::make_uint(diff.new_warnings));
    root.set("resolved_errors", JsonValue::make_uint(diff.resolved_errors));
    root.set("resolved_warnings", JsonValue::make_uint(diff.resolved_warnings));
    return root;
}

}  // namespace kvbg
