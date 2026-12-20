#include "kvbg/policy.hpp"

#include <cmath>
#include <cstdio>
#include <ctime>
#include <string>

namespace kvbg {

namespace {

bool is_leap_year(int year) {
    return (year % 4 == 0 && year % 100 != 0) || (year % 400 == 0);
}

int parse_digits(std::string_view s, std::size_t start, std::size_t len) {
    int v = 0;
    for (std::size_t i = 0; i < len; ++i) {
        const char ch = s[start + i];
        if (ch < '0' || ch > '9') {
            return -1;
        }
        v = v * 10 + (ch - '0');
    }
    return v;
}

bool read_policy_double(const JsonValue& obj,
                        std::string_view key,
                        double min_v,
                        double max_v,
                        double& out,
                        std::string& err) {
    const JsonValue* v = obj.find(key);
    if (!v) {
        return true;
    }
    if (!v->is_number() || !std::isfinite(v->num_val)) {
        err = "policy field '" + std::string(key) + "' must be a finite number";
        return false;
    }
    if (v->num_val < min_v || v->num_val > max_v) {
        err = "policy field '" + std::string(key) + "' is out of allowed range";
        return false;
    }
    out = v->num_val;
    return true;
}

bool read_policy_uint(const JsonValue& obj,
                      std::string_view key,
                      uint64_t& out,
                      std::string& err) {
    const JsonValue* v = obj.find(key);
    if (!v) {
        return true;
    }
    if (!v->is_number() || !v->is_integer || v->is_negative) {
        err = "policy field '" + std::string(key) + "' must be a non-negative integer";
        return false;
    }
    out = v->u64_val;
    return true;
}

}  // namespace

bool is_valid_iso_date(std::string_view date) {
    if (date.size() != 10 || date[4] != '-' || date[7] != '-') {
        return false;
    }
    const int year = parse_digits(date, 0, 4);
    const int month = parse_digits(date, 5, 2);
    const int day = parse_digits(date, 8, 2);
    if (year < 1970 || year > 9999 || month < 1 || month > 12 || day < 1) {
        return false;
    }
    static constexpr int kDaysInMonth[12] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
    int max_day = kDaysInMonth[month - 1];
    if (month == 2 && is_leap_year(year)) {
        max_day = 29;
    }
    return day <= max_day;
}

std::string current_utc_date() {
    const std::time_t now = std::time(nullptr);
    std::tm utc_tm{};
#ifdef _WIN32
    gmtime_s(&utc_tm, &now);
#else
    gmtime_r(&now, &utc_tm);
#endif
    char buf[16] = {};
    std::snprintf(buf, sizeof(buf), "%04d-%02d-%02d", utc_tm.tm_year + 1900, utc_tm.tm_mon + 1,
                  utc_tm.tm_mday);
    return std::string(buf);
}

PolicyLoadResult load_policy_from_json(const JsonValue& root) {
    PolicyLoadResult res;
    if (!root.is_object()) {
        res.error = "policy root JSON value must be an object";
        return res;
    }
    Policy p;
    p.loaded_from_file = true;

    if (!read_policy_double(root, "max_kv_share", 0.0, 1.0, p.max_kv_share, res.error)) {
        return res;
    }
    if (!read_policy_double(root, "max_fragmentation", 0.0, 1.0, p.max_fragmentation, res.error)) {
        return res;
    }
    if (!read_policy_double(root, "min_ridge_ratio", 0.0, 10.0, p.min_ridge_ratio, res.error)) {
        return res;
    }
    if (const JsonValue* v = root.find("require_compressed_kv")) {
        if (!v->is_bool()) {
            res.error = "policy field 'require_compressed_kv' must be a boolean";
            return res;
        }
        p.require_compressed_kv = v->bool_val;
    }
    if (!read_policy_uint(root, "min_os_reserve_bytes_discrete", p.min_os_reserve_bytes_discrete,
                          res.error)) {
        return res;
    }
    if (!read_policy_uint(root, "min_os_reserve_bytes_unified", p.min_os_reserve_bytes_unified,
                          res.error)) {
        return res;
    }
    if (const JsonValue* v = root.find("min_os_reserve_bytes")) {
        if (!v->is_number() || !v->is_integer || v->is_negative) {
            res.error = "policy field 'min_os_reserve_bytes' must be a non-negative integer";
            return res;
        }
        p.min_os_reserve_bytes_discrete = v->u64_val;
        p.min_os_reserve_bytes_unified = v->u64_val;
    }
    if (!read_policy_uint(root, "min_workspace_bytes", p.min_workspace_bytes, res.error)) {
        return res;
    }

    if (const JsonValue* sups = root.find("suppressions")) {
        if (!sups->is_array()) {
            res.error = "policy field 'suppressions' must be an array";
            return res;
        }
        for (const auto& item : sups->array_val) {
            if (!item.is_object()) {
                res.error = "each entry in policy 'suppressions' must be an object";
                return res;
            }
            SuppressionEntry se;
            if (const JsonValue* r = item.find("rule_id")) {
                if (!r->is_string()) {
                    res.error = "suppression 'rule_id' must be a string";
                    return res;
                }
                se.rule_id = r->str_val;
            }
            if (const JsonValue* rs = item.find("reason")) {
                if (!rs->is_string()) {
                    res.error = "suppression 'reason' must be a string";
                    return res;
                }
                se.reason = rs->str_val;
            }
            if (const JsonValue* ow = item.find("owner")) {
                if (!ow->is_string()) {
                    res.error = "suppression 'owner' must be a string";
                    return res;
                }
                se.owner = ow->str_val;
            }
            if (const JsonValue* ex = item.find("expires")) {
                if (!ex->is_string()) {
                    res.error = "suppression 'expires' must be a string";
                    return res;
                }
                se.expires = ex->str_val;
            }
            p.suppressions.push_back(std::move(se));
        }
    }

    res.ok = true;
    res.policy = std::move(p);
    return res;
}

PolicyLoadResult load_policy_from_string(std::string_view json_text) {
    const JsonParseResult parsed = parse_json(json_text);
    if (!parsed.ok) {
        PolicyLoadResult res;
        res.error = "policy JSON parse error at byte " + std::to_string(parsed.offset) + ": " +
                    parsed.error;
        return res;
    }
    return load_policy_from_json(parsed.value);
}

PolicyLoadResult load_policy_from_file(const std::string& path) {
    const JsonParseResult parsed = read_and_parse_json_file(path);
    if (!parsed.ok) {
        PolicyLoadResult res;
        res.error = "policy JSON parse error in '" + path + "' at byte " +
                    std::to_string(parsed.offset) + ": " + parsed.error;
        return res;
    }
    return load_policy_from_json(parsed.value);
}

}  // namespace kvbg
