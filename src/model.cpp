#include "kvbg/model.hpp"

#include <cmath>
#include <string>

namespace kvbg {

const std::vector<QuantScheme>& all_quant_schemes() {
    // Exact ggml/llama.cpp block element counts and byte sizes for q*_0 / q*_k.
    static const std::vector<QuantScheme> kSchemes = {
        {"fp32", 1, 4, true},
        {"fp16", 1, 2, true},
        {"bf16", 1, 2, true},
        {"fp8", 1, 1, false},
        {"int8", 1, 1, false},
        {"q8_0", 32, 34, false},
        {"q6_k", 256, 210, false},
        {"q5_k", 256, 176, false},
        {"q4_k", 256, 144, false},
        {"q4_0", 32, 18, false},
        {"q2_k", 256, 84, false},
    };
    return kSchemes;
}

std::optional<QuantScheme> lookup_quant_scheme(std::string_view name) {
    for (const auto& s : all_quant_schemes()) {
        if (s.name == name) {
            return s;
        }
    }
    return std::nullopt;
}

namespace {

bool read_uint_field(const JsonValue& obj,
                     std::string_view key,
                     bool required,
                     uint64_t& out,
                     bool& present,
                     std::string_view section,
                     std::vector<std::string>& schema_issues,
                     std::string& fatal_err) {
    present = false;
    const JsonValue* v = obj.find(key);
    if (!v) {
        if (required) {
            schema_issues.push_back("missing required field: " + std::string(section) + "." +
                                    std::string(key));
        }
        return true;
    }
    if (!v->is_number() || !v->is_integer || v->is_negative) {
        fatal_err = "field '" + std::string(section) + "." + std::string(key) +
                    "' must be a non-negative integer";
        return false;
    }
    out = v->u64_val;
    present = true;
    return true;
}

bool read_double_field(const JsonValue& obj,
                       std::string_view key,
                       bool required,
                       double& out,
                       bool& present,
                       std::string_view section,
                       std::vector<std::string>& schema_issues,
                       std::string& fatal_err) {
    present = false;
    const JsonValue* v = obj.find(key);
    if (!v) {
        if (required) {
            schema_issues.push_back("missing required field: " + std::string(section) + "." +
                                    std::string(key));
        }
        return true;
    }
    if (!v->is_number() || !std::isfinite(v->num_val)) {
        fatal_err = "field '" + std::string(section) + "." + std::string(key) +
                    "' must be a finite number";
        return false;
    }
    out = v->num_val;
    present = true;
    return true;
}

bool read_string_field(const JsonValue& obj,
                       std::string_view key,
                       bool required,
                       std::string& out,
                       bool& present,
                       std::string_view section,
                       std::vector<std::string>& schema_issues,
                       std::string& fatal_err) {
    present = false;
    const JsonValue* v = obj.find(key);
    if (!v) {
        if (required) {
            schema_issues.push_back("missing required field: " + std::string(section) + "." +
                                    std::string(key));
        }
        return true;
    }
    if (!v->is_string()) {
        fatal_err = "field '" + std::string(section) + "." + std::string(key) +
                    "' must be a string";
        return false;
    }
    out = v->str_val;
    present = true;
    if (required && out.empty()) {
        schema_issues.push_back("required field is empty: " + std::string(section) + "." +
                                std::string(key));
    }
    return true;
}

}  // namespace

ProfileLoadResult load_profile_from_json(const JsonValue& root) {
    ProfileLoadResult res;
    if (!root.is_object()) {
        res.error = "profile root JSON value must be an object";
        return res;
    }

    Profile p;
    bool present = false;

    if (!read_string_field(root, "name", true, p.name, present, "profile",
                           p.schema_issues, res.error)) {
        return res;
    }
    if (!read_string_field(root, "description", false, p.description, present, "profile",
                           p.schema_issues, res.error)) {
        return res;
    }

    const JsonValue* model_obj = root.find("model");
    if (!model_obj) {
        p.schema_issues.push_back("missing required object: model");
    } else if (!model_obj->is_object()) {
        res.error = "field 'model' must be a JSON object";
        return res;
    } else {
        auto& m = p.model;
        if (!read_uint_field(*model_obj, "total_params", true, m.total_params, present, "model",
                             p.schema_issues, res.error)) return res;
        if (!read_uint_field(*model_obj, "active_params", false, m.active_params,
                             m.has_active_params, "model", p.schema_issues, res.error)) return res;
        if (!m.has_active_params) {
            m.active_params = m.total_params;
        }
        if (!read_string_field(*model_obj, "weight_bits", true, m.weight_bits, present, "model",
                               p.schema_issues, res.error)) return res;
        if (!read_string_field(*model_obj, "kv_bits", true, m.kv_bits, present, "model",
                               p.schema_issues, res.error)) return res;
        if (!read_string_field(*model_obj, "attention", true, m.attention, present, "model",
                               p.schema_issues, res.error)) return res;
        if (!read_uint_field(*model_obj, "n_layers", true, m.n_layers, present, "model",
                             p.schema_issues, res.error)) return res;
        if (!read_uint_field(*model_obj, "kv_layers", false, m.kv_layers, m.has_kv_layers, "model",
                             p.schema_issues, res.error)) return res;
        if (!m.has_kv_layers) {
            m.kv_layers = m.n_layers;
        }
        if (!read_uint_field(*model_obj, "n_q_heads", true, m.n_q_heads, present, "model",
                             p.schema_issues, res.error)) return res;
        if (!read_uint_field(*model_obj, "n_kv_heads", true, m.n_kv_heads, present, "model",
                             p.schema_issues, res.error)) return res;
        if (!read_uint_field(*model_obj, "head_dim", true, m.head_dim, present, "model",
                             p.schema_issues, res.error)) return res;
        if (!read_uint_field(*model_obj, "kv_lora_rank", false, m.kv_lora_rank, present, "model",
                             p.schema_issues, res.error)) return res;
        if (!read_uint_field(*model_obj, "qk_rope_head_dim", false, m.qk_rope_head_dim, present,
                             "model", p.schema_issues, res.error)) return res;
        if (!read_uint_field(*model_obj, "window_size", false, m.window_size, present, "model",
                             p.schema_issues, res.error)) return res;
        if (!read_uint_field(*model_obj, "sink_tokens", false, m.sink_tokens, present, "model",
                             p.schema_issues, res.error)) return res;
        if (!read_uint_field(*model_obj, "recurrent_state_bytes_per_layer", false,
                             m.recurrent_state_bytes_per_layer, present, "model",
                             p.schema_issues, res.error)) return res;
        if (!read_uint_field(*model_obj, "total_experts", false, m.total_experts, present, "model",
                             p.schema_issues, res.error)) return res;
        if (!read_uint_field(*model_obj, "active_experts", false, m.active_experts, present,
                             "model", p.schema_issues, res.error)) return res;
    }

    const JsonValue* wl_obj = root.find("workload");
    if (!wl_obj) {
        p.schema_issues.push_back("missing required object: workload");
    } else if (!wl_obj->is_object()) {
        res.error = "field 'workload' must be a JSON object";
        return res;
    } else {
        auto& w = p.workload;
        if (!read_uint_field(*wl_obj, "seq_len", true, w.seq_len, present, "workload",
                             p.schema_issues, res.error)) return res;
        if (!read_uint_field(*wl_obj, "prompt_len", false, w.prompt_len, w.has_prompt_len,
                             "workload", p.schema_issues, res.error)) return res;
        if (!w.has_prompt_len) {
            w.prompt_len = w.seq_len;
        }
        if (!read_uint_field(*wl_obj, "batch_size", true, w.batch_size, present, "workload",
                             p.schema_issues, res.error)) return res;
        if (!read_uint_field(*wl_obj, "block_size", false, w.block_size, present, "workload",
                             p.schema_issues, res.error)) return res;
        if (!read_uint_field(*wl_obj, "block_metadata_bytes", false, w.block_metadata_bytes,
                             present, "workload", p.schema_issues, res.error)) return res;
        if (!read_uint_field(*wl_obj, "min_batch_size", false, w.min_batch_size, present,
                             "workload", p.schema_issues, res.error)) return res;
        if (!read_double_field(*wl_obj, "target_tpot_ms", false, w.target_tpot_ms, present,
                               "workload", p.schema_issues, res.error)) return res;
        if (!read_double_field(*wl_obj, "target_ttft_ms", false, w.target_ttft_ms, present,
                               "workload", p.schema_issues, res.error)) return res;
        if (!read_uint_field(*wl_obj, "draft_tokens_per_step", false, w.draft_tokens_per_step,
                             present, "workload", p.schema_issues, res.error)) return res;
    }

    const JsonValue* hw_obj = root.find("hardware");
    if (!hw_obj) {
        p.schema_issues.push_back("missing required object: hardware");
    } else if (!hw_obj->is_object()) {
        res.error = "field 'hardware' must be a JSON object";
        return res;
    } else {
        auto& h = p.hardware;
        if (!read_string_field(*hw_obj, "memory_mode", true, h.memory_mode, present, "hardware",
                               p.schema_issues, res.error)) return res;
        if (!read_uint_field(*hw_obj, "total_memory_bytes", true, h.total_memory_bytes, present,
                             "hardware", p.schema_issues, res.error)) return res;
        if (!read_double_field(*hw_obj, "unified_usable_ratio", false, h.unified_usable_ratio,
                               present, "hardware", p.schema_issues, res.error)) return res;
        if (!read_double_field(*hw_obj, "mem_bandwidth_gbps", true, h.mem_bandwidth_gbps, present,
                               "hardware", p.schema_issues, res.error)) return res;
        if (!read_double_field(*hw_obj, "peak_tflops", true, h.peak_tflops, present, "hardware",
                               p.schema_issues, res.error)) return res;
        if (!read_uint_field(*hw_obj, "os_reserve_bytes", false, h.os_reserve_bytes,
                             h.has_os_reserve, "hardware", p.schema_issues, res.error)) return res;
        if (!read_uint_field(*hw_obj, "workspace_bytes", false, h.workspace_bytes,
                             h.has_workspace, "hardware", p.schema_issues, res.error)) return res;
    }

    const JsonValue* ex_obj = root.find("extras");
    if (ex_obj) {
        if (!ex_obj->is_object()) {
            res.error = "field 'extras' must be a JSON object";
            return res;
        }
        auto& e = p.extras;
        if (!read_uint_field(*ex_obj, "draft_params", false, e.draft_params, present, "extras",
                             p.schema_issues, res.error)) return res;
        if (!read_string_field(*ex_obj, "draft_weight_bits", false, e.draft_weight_bits, present,
                               "extras", p.schema_issues, res.error)) return res;
        if (!read_string_field(*ex_obj, "draft_kv_bits", false, e.draft_kv_bits, present,
                               "extras", p.schema_issues, res.error)) return res;
        if (!read_uint_field(*ex_obj, "draft_kv_layers", false, e.draft_kv_layers, present,
                             "extras", p.schema_issues, res.error)) return res;
        if (!read_uint_field(*ex_obj, "draft_n_kv_heads", false, e.draft_n_kv_heads, present,
                             "extras", p.schema_issues, res.error)) return res;
        if (!read_uint_field(*ex_obj, "draft_head_dim", false, e.draft_head_dim, present,
                             "extras", p.schema_issues, res.error)) return res;
        if (!read_uint_field(*ex_obj, "adapter_bytes", false, e.adapter_bytes, present, "extras",
                             p.schema_issues, res.error)) return res;
        if (!read_uint_field(*ex_obj, "adapter_count", false, e.adapter_count, present, "extras",
                             p.schema_issues, res.error)) return res;
    }

    res.ok = true;
    res.profile = std::move(p);
    return res;
}

ProfileLoadResult load_profile_from_string(std::string_view json_text) {
    const JsonParseResult parsed = parse_json(json_text);
    if (!parsed.ok) {
        ProfileLoadResult res;
        res.error = "JSON parse error at byte " + std::to_string(parsed.offset) + ": " +
                    parsed.error;
        return res;
    }
    return load_profile_from_json(parsed.value);
}

ProfileLoadResult load_profile_from_file(const std::string& path) {
    const JsonParseResult parsed = read_and_parse_json_file(path);
    if (!parsed.ok) {
        ProfileLoadResult res;
        res.error = "JSON parse error in '" + path + "' at byte " + std::to_string(parsed.offset) +
                    ": " + parsed.error;
        return res;
    }
    return load_profile_from_json(parsed.value);
}

}  // namespace kvbg
