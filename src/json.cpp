#include "kvbg/json.hpp"

#include <cerrno>
#include <charconv>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <limits>
#include <sstream>
#include <unordered_set>

namespace kvbg {

JsonValue::JsonValue() = default;
JsonValue::~JsonValue() = default;
JsonValue::JsonValue(const JsonValue&) = default;
JsonValue::JsonValue(JsonValue&&) noexcept = default;
JsonValue& JsonValue::operator=(const JsonValue&) = default;
JsonValue& JsonValue::operator=(JsonValue&&) noexcept = default;

JsonValue JsonValue::make_null() {
    JsonValue v;
    v.type = Type::Null;
    return v;
}

JsonValue JsonValue::make_bool(bool b) {
    JsonValue v;
    v.type = Type::Bool;
    v.bool_val = b;
    return v;
}

JsonValue JsonValue::make_uint(uint64_t u) {
    JsonValue v;
    v.type = Type::Number;
    v.is_integer = true;
    v.is_negative = false;
    v.u64_val = u;
    if (u <= static_cast<uint64_t>(std::numeric_limits<int64_t>::max())) {
        v.i64_val = static_cast<int64_t>(u);
    }
    v.num_val = static_cast<double>(u);
    return v;
}

JsonValue JsonValue::make_int(int64_t i) {
    JsonValue v;
    v.type = Type::Number;
    v.is_integer = true;
    v.is_negative = (i < 0);
    v.i64_val = i;
    if (i >= 0) {
        v.u64_val = static_cast<uint64_t>(i);
    }
    v.num_val = static_cast<double>(i);
    return v;
}

JsonValue JsonValue::make_double(double d) {
    JsonValue v;
    v.type = Type::Number;
    v.is_integer = false;
    v.is_negative = (d < 0.0);
    v.num_val = d;
    return v;
}

JsonValue JsonValue::make_string(std::string s) {
    JsonValue v;
    v.type = Type::String;
    v.str_val = std::move(s);
    return v;
}

JsonValue JsonValue::make_array() {
    JsonValue v;
    v.type = Type::Array;
    return v;
}

JsonValue JsonValue::make_object() {
    JsonValue v;
    v.type = Type::Object;
    return v;
}

const JsonValue* JsonValue::find(std::string_view key) const {
    if (type != Type::Object) {
        return nullptr;
    }
    for (const auto& entry : object_val) {
        if (entry.first == key) {
            return &entry.second;
        }
    }
    return nullptr;
}

void JsonValue::set(std::string key, JsonValue value) {
    if (type != Type::Object) {
        type = Type::Object;
        object_val.clear();
    }
    for (auto& entry : object_val) {
        if (entry.first == key) {
            entry.second = std::move(value);
            return;
        }
    }
    object_val.push_back(JsonField{std::move(key), std::move(value)});
}

void JsonValue::push_back(JsonValue value) {
    if (type != Type::Array) {
        type = Type::Array;
        array_val.clear();
    }
    array_val.push_back(std::move(value));
}

namespace {

bool validate_utf8(std::string_view s, std::size_t& bad_offset, std::string& err) {
    std::size_t i = 0;
    while (i < s.size()) {
        const auto c = static_cast<unsigned char>(s[i]);
        if (c < 0x80u) {
            ++i;
            continue;
        }
        if ((c & 0xE0u) == 0xC0u) {
            if (i + 1 >= s.size()) {
                bad_offset = i;
                err = "truncated 2-byte UTF-8 sequence";
                return false;
            }
            const auto c1 = static_cast<unsigned char>(s[i + 1]);
            if ((c1 & 0xC0u) != 0x80u) {
                bad_offset = i;
                err = "invalid UTF-8 continuation byte";
                return false;
            }
            const uint32_t cp = ((c & 0x1Fu) << 6) | (c1 & 0x3Fu);
            if (cp < 0x80u) {
                bad_offset = i;
                err = "overlong 2-byte UTF-8 sequence";
                return false;
            }
            i += 2;
            continue;
        }
        if ((c & 0xF0u) == 0xE0u) {
            if (i + 2 >= s.size()) {
                bad_offset = i;
                err = "truncated 3-byte UTF-8 sequence";
                return false;
            }
            const auto c1 = static_cast<unsigned char>(s[i + 1]);
            const auto c2 = static_cast<unsigned char>(s[i + 2]);
            if ((c1 & 0xC0u) != 0x80u || (c2 & 0xC0u) != 0x80u) {
                bad_offset = i;
                err = "invalid UTF-8 continuation byte";
                return false;
            }
            const uint32_t cp = ((c & 0x0Fu) << 12) | ((c1 & 0x3Fu) << 6) | (c2 & 0x3Fu);
            if (cp < 0x800u || (cp >= 0xD800u && cp <= 0xDFFFu)) {
                bad_offset = i;
                err = "overlong UTF-8 sequence or UTF-16 surrogate code point";
                return false;
            }
            i += 3;
            continue;
        }
        if ((c & 0xF8u) == 0xF0u) {
            if (i + 3 >= s.size()) {
                bad_offset = i;
                err = "truncated 4-byte UTF-8 sequence";
                return false;
            }
            const auto c1 = static_cast<unsigned char>(s[i + 1]);
            const auto c2 = static_cast<unsigned char>(s[i + 2]);
            const auto c3 = static_cast<unsigned char>(s[i + 3]);
            if ((c1 & 0xC0u) != 0x80u || (c2 & 0xC0u) != 0x80u || (c3 & 0xC0u) != 0x80u) {
                bad_offset = i;
                err = "invalid UTF-8 continuation byte";
                return false;
            }
            const uint32_t cp = ((c & 0x07u) << 18) | ((c1 & 0x3Fu) << 12) |
                                ((c2 & 0x3Fu) << 6) | (c3 & 0x3Fu);
            if (cp < 0x10000u || cp > 0x10FFFFu) {
                bad_offset = i;
                err = "overlong or out-of-range 4-byte UTF-8 sequence";
                return false;
            }
            i += 4;
            continue;
        }
        bad_offset = i;
        err = "invalid UTF-8 lead byte";
        return false;
    }
    return true;
}

void append_utf8(std::string& out, uint32_t cp) {
    if (cp <= 0x7Fu) {
        out.push_back(static_cast<char>(cp));
    } else if (cp <= 0x7FFu) {
        out.push_back(static_cast<char>(0xC0u | (cp >> 6)));
        out.push_back(static_cast<char>(0x80u | (cp & 0x3Fu)));
    } else if (cp <= 0xFFFFu) {
        out.push_back(static_cast<char>(0xE0u | (cp >> 12)));
        out.push_back(static_cast<char>(0x80u | ((cp >> 6) & 0x3Fu)));
        out.push_back(static_cast<char>(0x80u | (cp & 0x3Fu)));
    } else {
        out.push_back(static_cast<char>(0xF0u | (cp >> 18)));
        out.push_back(static_cast<char>(0x80u | ((cp >> 12) & 0x3Fu)));
        out.push_back(static_cast<char>(0x80u | ((cp >> 6) & 0x3Fu)));
        out.push_back(static_cast<char>(0x80u | (cp & 0x3Fu)));
    }
}

class Parser {
public:
    Parser(std::string_view input, std::size_t max_depth)
        : input_(input), max_depth_(max_depth) {}

    JsonParseResult run() {
        JsonParseResult res;
        skip_ws();
        if (pos_ >= input_.size()) {
            res.error = "empty JSON input";
            res.offset = pos_;
            return res;
        }
        if (!parse_value(res.value, 0)) {
            res.error = error_;
            res.offset = err_offset_;
            return res;
        }
        skip_ws();
        if (pos_ != input_.size()) {
            res.error = "trailing tokens after JSON root value";
            res.offset = pos_;
            return res;
        }
        res.ok = true;
        return res;
    }

private:
    std::string_view input_;
    std::size_t max_depth_;
    std::size_t pos_ = 0;
    std::string error_;
    std::size_t err_offset_ = 0;

    bool fail(std::string msg, std::size_t offset) {
        error_ = std::move(msg);
        err_offset_ = offset;
        return false;
    }

    void skip_ws() {
        while (pos_ < input_.size()) {
            const char ch = input_[pos_];
            if (ch == ' ' || ch == '\t' || ch == '\r' || ch == '\n') {
                ++pos_;
            } else {
                break;
            }
        }
    }

    bool parse_value(JsonValue& out, std::size_t depth) {
        skip_ws();
        if (pos_ >= input_.size()) {
            return fail("unexpected end of JSON input", pos_);
        }
        const char ch = input_[pos_];
        switch (ch) {
            case '{':
                return parse_object(out, depth + 1);
            case '[':
                return parse_array(out, depth + 1);
            case '"': {
                std::string s;
                if (!parse_string(s)) {
                    return false;
                }
                out = JsonValue::make_string(std::move(s));
                return true;
            }
            case 't':
                return parse_literal("true", JsonValue::make_bool(true), out);
            case 'f':
                return parse_literal("false", JsonValue::make_bool(false), out);
            case 'n':
                return parse_literal("null", JsonValue::make_null(), out);
            default:
                if (ch == '-' || (ch >= '0' && ch <= '9')) {
                    return parse_number(out);
                }
                return fail(std::string("unexpected character '") + ch + "' in JSON", pos_);
        }
    }

    bool parse_literal(std::string_view lit, JsonValue val, JsonValue& out) {
        if (input_.substr(pos_, lit.size()) != lit) {
            return fail(std::string("invalid literal, expected ") + std::string(lit), pos_);
        }
        pos_ += lit.size();
        out = std::move(val);
        return true;
    }

    bool parse_hex4(uint32_t& out) {
        if (pos_ + 4 > input_.size()) {
            return fail("truncated \\uXXXX escape sequence", pos_);
        }
        uint32_t val = 0;
        for (std::size_t i = 0; i < 4; ++i) {
            const char ch = input_[pos_ + i];
            val <<= 4;
            if (ch >= '0' && ch <= '9') {
                val |= static_cast<uint32_t>(ch - '0');
            } else if (ch >= 'a' && ch <= 'f') {
                val |= static_cast<uint32_t>(10 + ch - 'a');
            } else if (ch >= 'A' && ch <= 'F') {
                val |= static_cast<uint32_t>(10 + ch - 'A');
            } else {
                return fail("invalid hex digit in \\uXXXX escape sequence", pos_ + i);
            }
        }
        pos_ += 4;
        out = val;
        return true;
    }

    bool parse_string(std::string& out) {
        if (pos_ >= input_.size() || input_[pos_] != '"') {
            return fail("expected '\"' to start JSON string", pos_);
        }
        ++pos_;
        out.clear();
        while (pos_ < input_.size()) {
            const auto ch = static_cast<unsigned char>(input_[pos_]);
            if (ch == '"') {
                ++pos_;
                return true;
            }
            if (ch < 0x20u) {
                return fail("unescaped control character in JSON string", pos_);
            }
            if (ch != '\\') {
                out.push_back(static_cast<char>(ch));
                ++pos_;
                continue;
            }
            ++pos_;
            if (pos_ >= input_.size()) {
                return fail("unterminated escape sequence in JSON string", pos_);
            }
            const char esc = input_[pos_++];
            switch (esc) {
                case '"': out.push_back('"'); break;
                case '\\': out.push_back('\\'); break;
                case '/': out.push_back('/'); break;
                case 'b': out.push_back('\b'); break;
                case 'f': out.push_back('\f'); break;
                case 'n': out.push_back('\n'); break;
                case 'r': out.push_back('\r'); break;
                case 't': out.push_back('\t'); break;
                case 'u': {
                    uint32_t hi = 0;
                    if (!parse_hex4(hi)) {
                        return false;
                    }
                    if (hi >= 0xDC00u && hi <= 0xDFFFu) {
                        return fail("unexpected low surrogate in JSON string", pos_ - 4);
                    }
                    if (hi >= 0xD800u && hi <= 0xDBFFu) {
                        if (pos_ + 2 > input_.size() || input_[pos_] != '\\' ||
                            input_[pos_ + 1] != 'u') {
                            return fail("missing low surrogate after high surrogate", pos_);
                        }
                        pos_ += 2;
                        uint32_t lo = 0;
                        if (!parse_hex4(lo)) {
                            return false;
                        }
                        if (lo < 0xDC00u || lo > 0xDFFFu) {
                            return fail("invalid low surrogate code unit", pos_ - 4);
                        }
                        const uint32_t cp =
                            0x10000u + (((hi - 0xD800u) << 10) | (lo - 0xDC00u));
                        append_utf8(out, cp);
                    } else {
                        append_utf8(out, hi);
                    }
                    break;
                }
                default:
                    return fail("invalid escape character in JSON string", pos_ - 1);
            }
        }
        return fail("unterminated JSON string", pos_);
    }

    bool parse_number(JsonValue& out) {
        const std::size_t start = pos_;
        bool neg = false;
        if (input_[pos_] == '-') {
            neg = true;
            ++pos_;
            if (pos_ >= input_.size()) {
                return fail("incomplete negative number", start);
            }
        }
        if (input_[pos_] == '0') {
            ++pos_;
            if (pos_ < input_.size() && input_[pos_] >= '0' && input_[pos_] <= '9') {
                return fail("leading zeros are forbidden in JSON numbers", start);
            }
        } else if (input_[pos_] >= '1' && input_[pos_] <= '9') {
            while (pos_ < input_.size() && input_[pos_] >= '0' && input_[pos_] <= '9') {
                ++pos_;
            }
        } else {
            return fail("invalid JSON number", start);
        }

        bool is_float = false;
        if (pos_ < input_.size() && input_[pos_] == '.') {
            is_float = true;
            ++pos_;
            if (pos_ >= input_.size() || input_[pos_] < '0' || input_[pos_] > '9') {
                return fail("fractional part must contain at least one digit", pos_);
            }
            while (pos_ < input_.size() && input_[pos_] >= '0' && input_[pos_] <= '9') {
                ++pos_;
            }
        }
        if (pos_ < input_.size() && (input_[pos_] == 'e' || input_[pos_] == 'E')) {
            is_float = true;
            ++pos_;
            if (pos_ < input_.size() && (input_[pos_] == '+' || input_[pos_] == '-')) {
                ++pos_;
            }
            if (pos_ >= input_.size() || input_[pos_] < '0' || input_[pos_] > '9') {
                return fail("exponent must contain at least one digit", pos_);
            }
            while (pos_ < input_.size() && input_[pos_] >= '0' && input_[pos_] <= '9') {
                ++pos_;
            }
        }

        const std::string_view token = input_.substr(start, pos_ - start);
        if (!is_float) {
            if (!neg) {
                uint64_t u = 0;
                const auto r = std::from_chars(token.data(), token.data() + token.size(), u);
                if (r.ec == std::errc() && r.ptr == token.data() + token.size()) {
                    out = JsonValue::make_uint(u);
                    return true;
                }
            } else {
                int64_t i = 0;
                const auto r = std::from_chars(token.data(), token.data() + token.size(), i);
                if (r.ec == std::errc() && r.ptr == token.data() + token.size()) {
                    out = JsonValue::make_int(i);
                    return true;
                }
            }
        }

        const std::string buf(token);
        errno = 0;
        char* end_ptr = nullptr;
        const double d = std::strtod(buf.c_str(), &end_ptr);
        if (end_ptr != buf.c_str() + buf.size() || !std::isfinite(d) || errno == ERANGE) {
            return fail("JSON number out of finite IEEE-754 double range", start);
        }
        out = JsonValue::make_double(d);
        return true;
    }

    bool parse_array(JsonValue& out, std::size_t depth) {
        if (depth > max_depth_) {
            return fail("JSON nesting depth exceeds limit", pos_);
        }
        ++pos_;  // skip '['
        out = JsonValue::make_array();
        skip_ws();
        if (pos_ < input_.size() && input_[pos_] == ']') {
            ++pos_;
            return true;
        }
        while (true) {
            JsonValue elem;
            if (!parse_value(elem, depth)) {
                return false;
            }
            out.push_back(std::move(elem));
            skip_ws();
            if (pos_ >= input_.size()) {
                return fail("unterminated JSON array", pos_);
            }
            if (input_[pos_] == ']') {
                ++pos_;
                return true;
            }
            if (input_[pos_] != ',') {
                return fail("expected ',' or ']' in JSON array", pos_);
            }
            ++pos_;
            skip_ws();
            if (pos_ < input_.size() && input_[pos_] == ']') {
                return fail("trailing comma in JSON array", pos_);
            }
        }
    }

    bool parse_object(JsonValue& out, std::size_t depth) {
        if (depth > max_depth_) {
            return fail("JSON nesting depth exceeds limit", pos_);
        }
        ++pos_;  // skip '{'
        out = JsonValue::make_object();
        skip_ws();
        if (pos_ < input_.size() && input_[pos_] == '}') {
            ++pos_;
            return true;
        }
        std::unordered_set<std::string> seen;
        while (true) {
            skip_ws();
            if (pos_ >= input_.size() || input_[pos_] != '"') {
                return fail("expected string key in JSON object", pos_);
            }
            const std::size_t key_offset = pos_;
            std::string key;
            if (!parse_string(key)) {
                return false;
            }
            if (!seen.insert(key).second) {
                return fail("duplicate key '" + key + "' in JSON object", key_offset);
            }
            skip_ws();
            if (pos_ >= input_.size() || input_[pos_] != ':') {
                return fail("expected ':' after key in JSON object", pos_);
            }
            ++pos_;
            JsonValue val;
            if (!parse_value(val, depth)) {
                return false;
            }
            out.object_val.push_back(JsonField{std::move(key), std::move(val)});
            skip_ws();
            if (pos_ >= input_.size()) {
                return fail("unterminated JSON object", pos_);
            }
            if (input_[pos_] == '}') {
                ++pos_;
                return true;
            }
            if (input_[pos_] != ',') {
                return fail("expected ',' or '}' in JSON object", pos_);
            }
            ++pos_;
            skip_ws();
            if (pos_ < input_.size() && input_[pos_] == '}') {
                return fail("trailing comma in JSON object", pos_);
            }
        }
    }
};

void stringify_impl(const JsonValue& v, std::string& out, bool pretty, std::size_t indent,
                    std::size_t level) {
    auto write_indent = [&](std::size_t lvl) {
        if (pretty) {
            out.append(lvl * indent, ' ');
        }
    };

    switch (v.type) {
        case JsonValue::Type::Null:
            out += "null";
            break;
        case JsonValue::Type::Bool:
            out += v.bool_val ? "true" : "false";
            break;
        case JsonValue::Type::Number:
            if (v.is_integer) {
                if (v.is_negative) {
                    out += std::to_string(v.i64_val);
                } else {
                    out += std::to_string(v.u64_val);
                }
            } else if (std::isfinite(v.num_val)) {
                std::ostringstream oss;
                oss << std::setprecision(12) << v.num_val;
                out += oss.str();
            } else {
                out += "null";
            }
            break;
        case JsonValue::Type::String:
            out.push_back('"');
            out += json_escape(v.str_val);
            out.push_back('"');
            break;
        case JsonValue::Type::Array:
            if (v.array_val.empty()) {
                out += "[]";
                break;
            }
            out.push_back('[');
            if (pretty) {
                out.push_back('\n');
            }
            for (std::size_t i = 0; i < v.array_val.size(); ++i) {
                write_indent(level + 1);
                stringify_impl(v.array_val[i], out, pretty, indent, level + 1);
                if (i + 1 < v.array_val.size()) {
                    out.push_back(',');
                }
                if (pretty) {
                    out.push_back('\n');
                }
            }
            write_indent(level);
            out.push_back(']');
            break;
        case JsonValue::Type::Object:
            if (v.object_val.empty()) {
                out += "{}";
                break;
            }
            out.push_back('{');
            if (pretty) {
                out.push_back('\n');
            }
            for (std::size_t i = 0; i < v.object_val.size(); ++i) {
                write_indent(level + 1);
                out.push_back('"');
                out += json_escape(v.object_val[i].first);
                out += pretty ? "\": " : "\":";
                stringify_impl(v.object_val[i].second, out, pretty, indent, level + 1);
                if (i + 1 < v.object_val.size()) {
                    out.push_back(',');
                }
                if (pretty) {
                    out.push_back('\n');
                }
            }
            write_indent(level);
            out.push_back('}');
            break;
    }
}

}  // namespace

JsonParseResult parse_json(std::string_view input,
                           std::size_t max_bytes,
                           std::size_t max_depth) {
    JsonParseResult res;
    if (input.size() > max_bytes) {
        res.error = "JSON input exceeds maximum allowed size of " + std::to_string(max_bytes) +
                    " bytes";
        return res;
    }
    if (input.size() >= 3 &&
        static_cast<unsigned char>(input[0]) == 0xEFu &&
        static_cast<unsigned char>(input[1]) == 0xBBu &&
        static_cast<unsigned char>(input[2]) == 0xBFu) {
        res.error = "UTF-8 BOM is not allowed in JSON input";
        return res;
    }
    std::size_t bad_offset = 0;
    std::string utf8_err;
    if (!validate_utf8(input, bad_offset, utf8_err)) {
        res.error = utf8_err;
        res.offset = bad_offset;
        return res;
    }
    Parser parser(input, max_depth);
    return parser.run();
}

JsonParseResult read_and_parse_json_file(const std::string& path,
                                         std::size_t max_bytes,
                                         std::size_t max_depth) {
    JsonParseResult res;
    namespace fs = std::filesystem;
    std::error_code ec;
    const fs::path p(path);
    const fs::file_status st = fs::status(p, ec);
    if (ec) {
        res.error = "cannot access file '" + path + "': " + ec.message();
        return res;
    }
    if (!fs::is_regular_file(st)) {
        res.error = "path is not a regular file: '" + path + "'";
        return res;
    }
    const auto fsize = fs::file_size(p, ec);
    if (ec) {
        res.error = "cannot stat file size '" + path + "': " + ec.message();
        return res;
    }
    if (fsize > max_bytes) {
        res.error = "JSON file exceeds maximum allowed size of " + std::to_string(max_bytes) +
                    " bytes";
        return res;
    }
    std::ifstream ifs(p, std::ios::binary);
    if (!ifs) {
        res.error = "failed to open file '" + path + "'";
        return res;
    }
    std::string content;
    content.resize(static_cast<std::size_t>(fsize));
    if (fsize > 0) {
        ifs.read(content.data(), static_cast<std::streamsize>(fsize));
        if (!ifs) {
            res.error = "I/O error while reading file '" + path + "'";
            return res;
        }
    }
    return parse_json(content, max_bytes, max_depth);
}

std::string json_escape(std::string_view s) {
    std::string out;
    out.reserve(s.size() + 8);
    static constexpr char kHex[] = "0123456789abcdef";
    for (char raw : s) {
        const auto c = static_cast<unsigned char>(raw);
        switch (c) {
            case '"': out += "\\\""; break;
            case '\\': out += "\\\\"; break;
            case '\b': out += "\\b"; break;
            case '\f': out += "\\f"; break;
            case '\n': out += "\\n"; break;
            case '\r': out += "\\r"; break;
            case '\t': out += "\\t"; break;
            default:
                if (c < 0x20u) {
                    out += "\\u00";
                    out.push_back(kHex[(c >> 4) & 0x0Fu]);
                    out.push_back(kHex[c & 0x0Fu]);
                } else {
                    out.push_back(static_cast<char>(c));
                }
                break;
        }
    }
    return out;
}

std::string json_stringify(const JsonValue& value, bool pretty, std::size_t indent) {
    std::string out;
    stringify_impl(value, out, pretty, indent, 0);
    return out;
}

}  // namespace kvbg
