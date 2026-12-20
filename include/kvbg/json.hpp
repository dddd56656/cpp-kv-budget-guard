#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace kvbg {

constexpr std::size_t kMaxJsonInputBytes = 4u * 1024u * 1024u;
constexpr std::size_t kMaxJsonNestingDepth = 64u;

struct JsonField;

struct JsonValue {
    enum class Type { Null, Bool, Number, String, Array, Object };

    Type type = Type::Null;
    bool bool_val = false;
    bool is_integer = false;
    bool is_negative = false;
    uint64_t u64_val = 0;
    int64_t i64_val = 0;
    double num_val = 0.0;
    std::string str_val;
    std::vector<JsonValue> array_val;
    std::vector<JsonField> object_val;

    JsonValue();
    ~JsonValue();
    JsonValue(const JsonValue&);
    JsonValue(JsonValue&&) noexcept;
    JsonValue& operator=(const JsonValue&);
    JsonValue& operator=(JsonValue&&) noexcept;

    static JsonValue make_null();
    static JsonValue make_bool(bool v);
    static JsonValue make_uint(uint64_t v);
    static JsonValue make_int(int64_t v);
    static JsonValue make_double(double v);
    static JsonValue make_string(std::string v);
    static JsonValue make_array();
    static JsonValue make_object();

    const JsonValue* find(std::string_view key) const;
    void set(std::string key, JsonValue value);
    void push_back(JsonValue value);

    bool is_null() const { return type == Type::Null; }
    bool is_bool() const { return type == Type::Bool; }
    bool is_number() const { return type == Type::Number; }
    bool is_string() const { return type == Type::String; }
    bool is_array() const { return type == Type::Array; }
    bool is_object() const { return type == Type::Object; }
};

struct JsonField {
    std::string first;
    JsonValue second;
};

struct JsonParseResult {
    bool ok = false;
    JsonValue value;
    std::string error;
    std::size_t offset = 0;
};

JsonParseResult parse_json(std::string_view input,
                           std::size_t max_bytes = kMaxJsonInputBytes,
                           std::size_t max_depth = kMaxJsonNestingDepth);

JsonParseResult read_and_parse_json_file(const std::string& path,
                                         std::size_t max_bytes = kMaxJsonInputBytes,
                                         std::size_t max_depth = kMaxJsonNestingDepth);

std::string json_escape(std::string_view s);
std::string json_stringify(const JsonValue& value, bool pretty = true, std::size_t indent = 2);

}  // namespace kvbg
