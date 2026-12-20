#pragma once

#include <string>
#include <string_view>
#include <vector>

namespace kvbg {

enum class Severity { Error, Warning };

struct RuleDefinition {
    std::string_view id;
    std::string_view name;
    Severity severity;
    std::string_view summary;
};

struct Finding {
    std::string rule_id;
    Severity severity = Severity::Error;
    std::string message;
    std::string uri;
    bool suppressed = false;
    std::string suppression_reason;
    std::string suppression_owner;
    std::string suppression_expires;
};

const std::vector<RuleDefinition>& all_rules();
const RuleDefinition* find_rule(std::string_view rule_id);
std::string_view severity_to_string(Severity sev);

}  // namespace kvbg
