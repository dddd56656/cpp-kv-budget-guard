#include "kvbg/calculator.hpp"

#include <algorithm>
#include <cmath>
#include <limits>
#include <string>

#include "kvbg/checked_math.hpp"

namespace kvbg {

namespace {

std::string classify_regime(double ai, double ridge) {
    if (ridge <= 0.0 || !std::isfinite(ai) || !std::isfinite(ridge)) {
        return "unknown";
    }
    const double ratio = ai / ridge;
    if (ratio < 0.95) {
        return "memory-bound";
    }
    if (ratio > 1.05) {
        return "compute-bound";
    }
    return "balanced";
}

bool is_known_attention(std::string_view att) {
    return att == "mha" || att == "gqa" || att == "mqa" || att == "mla" || att == "swa";
}

void record_overflow(EstimateReport& est, const char* kind, const std::string& desc) {
    if (std::string_view(kind) == "u32") {
        est.u32_overflow = true;
    } else if (std::string_view(kind) == "i64") {
        est.i64_overflow = true;
    } else if (std::string_view(kind) == "u64") {
        est.u64_overflow = true;
    }
    est.overflow_events.push_back(desc);
}

}  // namespace

EstimateReport estimate_profile(const Profile& profile) {
    EstimateReport est;
    est.geometry_issues = profile.schema_issues;

    const auto& m = profile.model;
    const auto& w = profile.workload;
    const auto& h = profile.hardware;
    const auto& e = profile.extras;

    // 1. Validate schemes & geometry (recorded as KBG012 findings, never silently ignored).
    const auto weight_scheme = lookup_quant_scheme(m.weight_bits);
    if (!m.weight_bits.empty() && !weight_scheme.has_value()) {
        est.geometry_issues.push_back("unsupported model.weight_bits scheme: " + m.weight_bits);
    }
    const auto kv_scheme = lookup_quant_scheme(m.kv_bits);
    if (!m.kv_bits.empty() && !kv_scheme.has_value()) {
        est.geometry_issues.push_back("unsupported model.kv_bits scheme: " + m.kv_bits);
    }
    if (!m.attention.empty() && !is_known_attention(m.attention)) {
        est.geometry_issues.push_back("unsupported model.attention type: " + m.attention);
    }
    if (!h.memory_mode.empty() && h.memory_mode != "discrete" && h.memory_mode != "unified") {
        est.geometry_issues.push_back("unsupported hardware.memory_mode: " + h.memory_mode);
    }

    if (m.total_params == 0) {
        est.geometry_issues.push_back("model.total_params must be > 0");
    }
    if (m.has_active_params && m.active_params == 0) {
        est.geometry_issues.push_back("model.active_params must be > 0 when specified");
    }
    if (m.active_params > m.total_params) {
        est.geometry_issues.push_back("model.active_params exceeds model.total_params");
    }
    if (m.n_layers == 0) {
        est.geometry_issues.push_back("model.n_layers must be > 0");
    }
    if (m.kv_layers > m.n_layers) {
        est.geometry_issues.push_back("model.kv_layers exceeds model.n_layers");
    }
    if (m.n_q_heads == 0) {
        est.geometry_issues.push_back("model.n_q_heads must be > 0");
    }
    if (m.n_kv_heads == 0) {
        est.geometry_issues.push_back("model.n_kv_heads must be > 0");
    }
    if (m.n_kv_heads > m.n_q_heads) {
        est.geometry_issues.push_back("model.n_kv_heads exceeds model.n_q_heads");
    }
    if (m.head_dim == 0) {
        est.geometry_issues.push_back("model.head_dim must be > 0");
    }
    if (m.attention == "mqa" && m.n_kv_heads != 1) {
        est.geometry_issues.push_back("model.attention 'mqa' requires model.n_kv_heads == 1");
    }
    if (m.attention == "mha" && m.n_kv_heads != m.n_q_heads) {
        est.geometry_issues.push_back(
            "model.attention 'mha' requires model.n_kv_heads == model.n_q_heads");
    }
    if (m.attention == "mla" && m.kv_lora_rank == 0) {
        est.geometry_issues.push_back("model.attention 'mla' requires model.kv_lora_rank > 0");
    }
    if (m.attention == "swa" && m.window_size == 0) {
        est.geometry_issues.push_back("model.attention 'swa' requires model.window_size > 0");
    }
    if (m.active_experts > 0 && m.total_experts == 0) {
        est.geometry_issues.push_back("model.active_experts > 0 requires model.total_experts > 0");
    }
    if (m.active_experts > m.total_experts) {
        est.geometry_issues.push_back("model.active_experts exceeds model.total_experts");
    }
    if (w.seq_len == 0) {
        est.geometry_issues.push_back("workload.seq_len must be > 0");
    }
    if (w.batch_size == 0) {
        est.geometry_issues.push_back("workload.batch_size must be > 0");
    }
    if (w.block_size == 0) {
        est.geometry_issues.push_back("workload.block_size must be > 0");
    }
    if (w.target_tpot_ms < 0.0 || w.target_ttft_ms < 0.0) {
        est.geometry_issues.push_back("workload latency targets must be >= 0");
    }
    if (h.total_memory_bytes == 0) {
        est.geometry_issues.push_back("hardware.total_memory_bytes must be > 0");
    }
    if (h.unified_usable_ratio <= 0.0 || h.unified_usable_ratio > 1.0) {
        est.geometry_issues.push_back("hardware.unified_usable_ratio must be in (0, 1]");
    }
    if (h.mem_bandwidth_gbps <= 0.0) {
        est.geometry_issues.push_back("hardware.mem_bandwidth_gbps must be > 0");
    }
    if (h.peak_tflops <= 0.0) {
        est.geometry_issues.push_back("hardware.peak_tflops must be > 0");
    }

    const std::string draft_w_name =
        e.draft_weight_bits.empty() ? m.weight_bits : e.draft_weight_bits;
    const auto draft_weight_scheme = lookup_quant_scheme(draft_w_name);
    if (!e.draft_weight_bits.empty() && !draft_weight_scheme.has_value()) {
        est.geometry_issues.push_back("unsupported extras.draft_weight_bits scheme: " +
                                      e.draft_weight_bits);
    }
    const std::string draft_kv_name = e.draft_kv_bits.empty() ? m.kv_bits : e.draft_kv_bits;
    const auto draft_kv_scheme = lookup_quant_scheme(draft_kv_name);
    if (!e.draft_kv_bits.empty() && !draft_kv_scheme.has_value()) {
        est.geometry_issues.push_back("unsupported extras.draft_kv_bits scheme: " +
                                      e.draft_kv_bits);
    }

    // 2. Usable memory budget.
    if (h.memory_mode == "unified") {
        const double ratio = std::clamp(h.unified_usable_ratio, 0.0, 1.0);
        const long double usable_ld =
            static_cast<long double>(h.total_memory_bytes) * static_cast<long double>(ratio);
        const long double max_u64 =
            static_cast<long double>(std::numeric_limits<uint64_t>::max());
        est.usable_memory_bytes = (usable_ld >= max_u64)
                                      ? std::numeric_limits<uint64_t>::max()
                                      : static_cast<uint64_t>(std::floor(usable_ld));
    } else {
        est.usable_memory_bytes = h.total_memory_bytes;
    }

    // 3. Weight bytes (total resident + active per decode token).
    bool ovf_weights = false;
    if (weight_scheme.has_value()) {
        est.weight_bytes = checked_block_bytes(m.total_params, weight_scheme->block_elems,
                                               weight_scheme->block_bytes, ovf_weights);
        est.active_weight_bytes = checked_block_bytes(m.active_params, weight_scheme->block_elems,
                                                      weight_scheme->block_bytes, ovf_weights);
        if (naive_i64_mul_overflow({m.total_params, weight_scheme->block_bytes})) {
            // Only flag i64 overflow if exact weight_bytes exceeds INT64_MAX.
            if (ovf_weights ||
                est.weight_bytes > static_cast<uint64_t>(std::numeric_limits<int64_t>::max())) {
                record_overflow(est, "i64", "weight byte sizing exceeds signed int64_t range");
            }
        }
        if (ovf_weights) {
            record_overflow(est, "u64", "weight byte sizing overflows uint64_t");
        }
    }

    // 4. Effective sequence length (SWA caps at window_size + sink_tokens).
    if (m.attention == "swa" && m.window_size > 0) {
        bool cap_ovf = false;
        const uint64_t cap = checked_add(m.window_size, m.sink_tokens, cap_ovf);
        est.effective_seq_len = cap_ovf ? w.seq_len : std::min(w.seq_len, cap);
    } else {
        est.effective_seq_len = w.seq_len;
    }

    // 5. KV cache sizing (exact overflow-checked uint64_t + naive u32/i64 detection).
    bool ovf_kv = false;
    uint64_t kv_elems_per_tok = 0;
    if (kv_scheme.has_value() && is_known_attention(m.attention) && m.kv_layers > 0) {
        if (m.attention == "mla") {
            bool sum_ovf = false;
            const uint64_t latent_dim = checked_add(m.kv_lora_rank, m.qk_rope_head_dim, sum_ovf);
            if (sum_ovf) {
                ovf_kv = true;
            }
            const uint64_t per_layer_bytes = checked_block_bytes(
                latent_dim, kv_scheme->block_elems, kv_scheme->block_bytes, ovf_kv);
            est.kv_bytes_per_token_per_seq = checked_mul(m.kv_layers, per_layer_bytes, ovf_kv);
            kv_elems_per_tok = checked_mul(m.kv_layers, latent_dim, ovf_kv);
            if (naive_u32_mul_overflow({m.kv_layers, latent_dim, est.effective_seq_len,
                                        w.batch_size})) {
                record_overflow(
                    est, "u32",
                    "naive uint32_t MLA KV element product overflows 32-bit range");
            }
            if (naive_i64_mul_overflow({m.kv_layers, latent_dim, est.effective_seq_len,
                                        w.batch_size})) {
                record_overflow(
                    est, "i64",
                    "naive int64_t MLA KV element product overflows signed 64-bit range");
            }
        } else {
            const uint64_t vec_dim = checked_mul(m.n_kv_heads, m.head_dim, ovf_kv);
            const uint64_t per_tensor_bytes = checked_block_bytes(
                vec_dim, kv_scheme->block_elems, kv_scheme->block_bytes, ovf_kv);
            const uint64_t per_layer_bytes = checked_mul(2, per_tensor_bytes, ovf_kv);
            est.kv_bytes_per_token_per_seq = checked_mul(m.kv_layers, per_layer_bytes, ovf_kv);
            kv_elems_per_tok = exact_u64_mul({2, m.kv_layers, m.n_kv_heads, m.head_dim}, ovf_kv);
            if (naive_u32_mul_overflow({2, m.kv_layers, m.n_kv_heads, m.head_dim,
                                        est.effective_seq_len, w.batch_size})) {
                record_overflow(
                    est, "u32",
                    "naive uint32_t KV-cache element product (2*kv_layers*n_kv_heads*head_dim*eff_seq*batch) overflows 32-bit range");
            }
            if (naive_i64_mul_overflow({2, m.kv_layers, m.n_kv_heads, m.head_dim,
                                        est.effective_seq_len, w.batch_size})) {
                record_overflow(
                    est, "i64",
                    "naive int64_t KV-cache element product overflows signed 64-bit range");
            }
        }

        const uint64_t total_kv_tokens =
            checked_mul(est.effective_seq_len, w.batch_size, ovf_kv);
        est.logical_kv_bytes =
            checked_mul(est.kv_bytes_per_token_per_seq, total_kv_tokens, ovf_kv);

        if (w.block_size > 0) {
            const auto bps = checked_ceil_div(est.effective_seq_len, w.block_size);
            est.blocks_per_seq = bps.value_or(0);
            est.total_blocks = checked_mul(est.blocks_per_seq, w.batch_size, ovf_kv);
            const uint64_t bytes_per_block =
                checked_mul(est.kv_bytes_per_token_per_seq, w.block_size, ovf_kv);
            est.allocated_kv_bytes = checked_mul(bytes_per_block, est.total_blocks, ovf_kv);
            est.block_metadata_bytes =
                checked_mul(est.total_blocks, w.block_metadata_bytes, ovf_kv);
            if (!ovf_kv && est.allocated_kv_bytes >= est.logical_kv_bytes) {
                est.wasted_kv_bytes = est.allocated_kv_bytes - est.logical_kv_bytes;
            }
            if (!ovf_kv && est.allocated_kv_bytes > 0) {
                est.fragmentation_ratio = static_cast<double>(est.wasted_kv_bytes) /
                                          static_cast<double>(est.allocated_kv_bytes);
            }
        }

        (void)kv_elems_per_tok;
        if (!est.u32_overflow &&
            (est.logical_kv_bytes > std::numeric_limits<uint32_t>::max() ||
             est.allocated_kv_bytes > std::numeric_limits<uint32_t>::max())) {
            record_overflow(est, "u32",
                            "KV-cache byte size exceeds 4 GiB naive uint32_t range");
        }
        if (ovf_kv) {
            record_overflow(est, "u64",
                            "exact uint64_t KV-cache or PagedAttention block sizing overflow");
        }
    }

    // 6. Hybrid recurrent/linear state bytes.
    bool ovf_misc = false;
    uint64_t recurrent_per_seq = 0;
    if (m.kv_layers < m.n_layers && m.recurrent_state_bytes_per_layer > 0) {
        const uint64_t rec_layers = m.n_layers - m.kv_layers;
        recurrent_per_seq =
            checked_mul(rec_layers, m.recurrent_state_bytes_per_layer, ovf_misc);
        est.recurrent_state_bytes = checked_mul(recurrent_per_seq, w.batch_size, ovf_misc);
    }

    // 7. Extras: speculative draft model + LoRA/adapter overhead.
    if (e.draft_params > 0 && draft_weight_scheme.has_value()) {
        est.draft_weight_bytes =
            checked_block_bytes(e.draft_params, draft_weight_scheme->block_elems,
                                draft_weight_scheme->block_bytes, ovf_misc);
    }
    uint64_t draft_kv_bytes_per_block = 0;
    uint64_t draft_kv_per_seq = 0;
    if (e.draft_kv_layers > 0 && e.draft_n_kv_heads > 0 && e.draft_head_dim > 0 &&
        draft_kv_scheme.has_value() && w.block_size > 0) {
        const uint64_t d_dim = checked_mul(e.draft_n_kv_heads, e.draft_head_dim, ovf_misc);
        const uint64_t d_per_tensor = checked_block_bytes(d_dim, draft_kv_scheme->block_elems,
                                                          draft_kv_scheme->block_bytes, ovf_misc);
        const uint64_t d_per_tok =
            checked_mul(checked_mul(2, e.draft_kv_layers, ovf_misc), d_per_tensor, ovf_misc);
        draft_kv_bytes_per_block = checked_mul(d_per_tok, w.block_size, ovf_misc);
        const auto d_bps = checked_ceil_div(w.seq_len, w.block_size);
        draft_kv_per_seq = checked_mul(draft_kv_bytes_per_block, d_bps.value_or(0), ovf_misc);
        est.draft_kv_bytes = checked_mul(draft_kv_per_seq, w.batch_size, ovf_misc);
    }
    est.adapter_total_bytes = checked_mul(e.adapter_bytes, e.adapter_count, ovf_misc);
    est.workspace_bytes = h.workspace_bytes;
    est.os_reserve_bytes = h.os_reserve_bytes;

    // 8. Total memory breakdown.
    bool ovf_total = ovf_weights || ovf_kv || ovf_misc;
    est.base_allocated_bytes = est.weight_bytes;
    est.base_allocated_bytes = checked_add(est.base_allocated_bytes, est.allocated_kv_bytes, ovf_total);
    est.base_allocated_bytes = checked_add(est.base_allocated_bytes, est.block_metadata_bytes, ovf_total);
    est.base_allocated_bytes = checked_add(est.base_allocated_bytes, est.recurrent_state_bytes, ovf_total);
    est.base_allocated_bytes = checked_add(est.base_allocated_bytes, est.workspace_bytes, ovf_total);
    est.base_allocated_bytes = checked_add(est.base_allocated_bytes, est.os_reserve_bytes, ovf_total);

    est.overhead_extra_bytes = checked_add(est.draft_weight_bytes, est.draft_kv_bytes, ovf_total);
    est.overhead_extra_bytes = checked_add(est.overhead_extra_bytes, est.adapter_total_bytes, ovf_total);

    est.total_allocated_bytes =
        checked_add(est.base_allocated_bytes, est.overhead_extra_bytes, ovf_total);

    if (ovf_misc || (ovf_total && !est.u64_overflow)) {
        record_overflow(est, "u64", "exact uint64_t total memory allocation sizing overflow");
    }
    if (!est.i64_overflow &&
        est.total_allocated_bytes > static_cast<uint64_t>(std::numeric_limits<int64_t>::max())) {
        record_overflow(est, "i64", "total allocated bytes exceed signed int64_t range");
    }

    if (est.total_allocated_bytes <= est.usable_memory_bytes && !est.u64_overflow) {
        est.headroom_bytes = est.usable_memory_bytes - est.total_allocated_bytes;
    }
    if (est.usable_memory_bytes > 0) {
        bool kv_sum_ovf = false;
        const uint64_t kv_total =
            checked_add(est.allocated_kv_bytes, est.block_metadata_bytes, kv_sum_ovf);
        est.kv_share_of_usable = static_cast<double>(kv_total) /
                                 static_cast<double>(est.usable_memory_bytes);
    }

    // 9. Exact integer Max-Fit Solver.
    bool fixed_ovf = false;
    uint64_t fixed_base = est.weight_bytes;
    fixed_base = checked_add(fixed_base, est.workspace_bytes, fixed_ovf);
    fixed_base = checked_add(fixed_base, est.os_reserve_bytes, fixed_ovf);
    uint64_t fixed_all = checked_add(fixed_base, est.draft_weight_bytes, fixed_ovf);
    fixed_all = checked_add(fixed_all, est.adapter_total_bytes, fixed_ovf);

    bool per_seq_ovf = false;
    uint64_t kv_per_block_per_seq =
        checked_mul(est.kv_bytes_per_token_per_seq, w.block_size, per_seq_ovf);
    uint64_t kv_per_seq = checked_mul(kv_per_block_per_seq, est.blocks_per_seq, per_seq_ovf);
    uint64_t meta_per_seq = checked_mul(est.blocks_per_seq, w.block_metadata_bytes, per_seq_ovf);
    uint64_t per_seq_base = checked_add(kv_per_seq, meta_per_seq, per_seq_ovf);
    per_seq_base = checked_add(per_seq_base, recurrent_per_seq, per_seq_ovf);
    uint64_t per_seq_all = checked_add(per_seq_base, draft_kv_per_seq, per_seq_ovf);

    if (!fixed_ovf && !per_seq_ovf && fixed_base <= est.usable_memory_bytes && per_seq_base > 0) {
        est.max_batch_without_extras = (est.usable_memory_bytes - fixed_base) / per_seq_base;
    }
    if (!fixed_ovf && !per_seq_ovf && fixed_all <= est.usable_memory_bytes && per_seq_all > 0) {
        est.max_batch_size = (est.usable_memory_bytes - fixed_all) / per_seq_all;
    }

    if (m.attention == "swa" && m.window_size > 0 && w.batch_size > 0 && !ovf_total &&
        est.total_allocated_bytes <= est.usable_memory_bytes && e.draft_kv_layers == 0) {
        est.max_seq_capped_by_swa = true;
        bool cap_ovf = false;
        est.max_seq_len = checked_add(m.window_size, m.sink_tokens, cap_ovf);
    } else if (w.batch_size > 0 && w.block_size > 0 && !fixed_ovf && !ovf_misc) {
        bool avail_ovf = false;
        const uint64_t fixed_plus_rec =
            checked_add(fixed_all, est.recurrent_state_bytes, avail_ovf);
        if (!avail_ovf && fixed_plus_rec <= est.usable_memory_bytes) {
            const uint64_t avail = est.usable_memory_bytes - fixed_plus_rec;
            bool blk_ovf = false;
            uint64_t per_block_per_seq =
                checked_add(kv_per_block_per_seq, w.block_metadata_bytes, blk_ovf);
            per_block_per_seq =
                checked_add(per_block_per_seq, draft_kv_bytes_per_block, blk_ovf);
            const uint64_t per_block_batch =
                checked_mul(per_block_per_seq, w.batch_size, blk_ovf);
            if (!blk_ovf && per_block_batch > 0) {
                const uint64_t max_blocks = avail / per_block_batch;
                bool seq_ovf = false;
                est.max_seq_len = checked_mul(max_blocks, w.block_size, seq_ovf);
                if (seq_ovf) {
                    est.max_seq_len = std::numeric_limits<uint64_t>::max();
                }
            }
        }
    }

    // 10. Analytical Roofline Model (theoretical lower bounds, NOT hardware benchmarks).
    const double bw_bytes_per_sec = h.mem_bandwidth_gbps * 1e9;
    const double peak_flops_per_sec = h.peak_tflops * 1e12;
    if (bw_bytes_per_sec > 0.0 && peak_flops_per_sec > 0.0) {
        est.ridge_point_flops_per_byte = peak_flops_per_sec / bw_bytes_per_sec;

        // Decode step (1 generated token per sequence).
        bool dec_ovf = false;
        uint64_t draft_read_mult = (w.draft_tokens_per_step > 0) ? w.draft_tokens_per_step : 1;
        uint64_t draft_bytes_dec = checked_mul(est.draft_weight_bytes, draft_read_mult, dec_ovf);
        draft_bytes_dec = checked_add(draft_bytes_dec, est.draft_kv_bytes, dec_ovf);

        est.decode_bytes_read = est.active_weight_bytes;
        est.decode_bytes_read =
            checked_add(est.decode_bytes_read, est.logical_kv_bytes, dec_ovf);
        est.decode_bytes_read =
            checked_add(est.decode_bytes_read, est.recurrent_state_bytes, dec_ovf);
        est.decode_bytes_read = checked_add(est.decode_bytes_read, draft_bytes_dec, dec_ovf);

        double decode_flops = 2.0 * static_cast<double>(m.active_params) *
                              static_cast<double>(w.batch_size);
        if (e.draft_params > 0) {
            decode_flops += 2.0 * static_cast<double>(e.draft_params) *
                            static_cast<double>(draft_read_mult) *
                            static_cast<double>(w.batch_size);
        }
        est.decode_flops = decode_flops;
        if (est.decode_bytes_read > 0) {
            est.decode_arithmetic_intensity =
                est.decode_flops / static_cast<double>(est.decode_bytes_read);
        }
        est.decode_mem_time_ms =
            (static_cast<double>(est.decode_bytes_read) / bw_bytes_per_sec) * 1000.0;
        est.decode_compute_time_ms = (est.decode_flops / peak_flops_per_sec) * 1000.0;
        est.tpot_lower_bound_ms = std::max(est.decode_mem_time_ms, est.decode_compute_time_ms);
        if (est.tpot_lower_bound_ms > 0.0 && w.batch_size > 0) {
            est.decode_tokens_per_sec_ceiling =
                (static_cast<double>(w.batch_size) * 1000.0) / est.tpot_lower_bound_ms;
        }
        est.decode_regime =
            classify_regime(est.decode_arithmetic_intensity, est.ridge_point_flops_per_byte);

        // Prefill step (prompt_len tokens per sequence).
        const uint64_t prompt_len = w.has_prompt_len ? w.prompt_len : w.seq_len;
        uint64_t prefill_eff_seq = prompt_len;
        if (m.attention == "swa" && m.window_size > 0) {
            bool cap_ovf = false;
            const uint64_t cap = checked_add(m.window_size, m.sink_tokens, cap_ovf);
            prefill_eff_seq = cap_ovf ? prompt_len : std::min(prompt_len, cap);
        }
        bool pre_ovf = false;
        const uint64_t prefill_kv_tokens = checked_mul(prefill_eff_seq, w.batch_size, pre_ovf);
        const uint64_t prefill_kv_write =
            checked_mul(est.kv_bytes_per_token_per_seq, prefill_kv_tokens, pre_ovf);
        est.prefill_bytes_read =
            checked_add(est.active_weight_bytes, prefill_kv_write, pre_ovf);
        est.prefill_flops = 2.0 * static_cast<double>(m.active_params) *
                            static_cast<double>(prompt_len) *
                            static_cast<double>(w.batch_size);
        if (est.prefill_bytes_read > 0) {
            est.prefill_arithmetic_intensity =
                est.prefill_flops / static_cast<double>(est.prefill_bytes_read);
        }
        est.prefill_mem_time_ms =
            (static_cast<double>(est.prefill_bytes_read) / bw_bytes_per_sec) * 1000.0;
        est.prefill_compute_time_ms = (est.prefill_flops / peak_flops_per_sec) * 1000.0;
        est.ttft_lower_bound_ms =
            std::max(est.prefill_mem_time_ms, est.prefill_compute_time_ms);
        est.prefill_regime =
            classify_regime(est.prefill_arithmetic_intensity, est.ridge_point_flops_per_byte);
    }

    return est;
}

}  // namespace kvbg
