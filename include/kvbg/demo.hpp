#pragma once

#include <cstddef>
#include <string>
#include <utility>
#include <vector>

#include "kvbg/json.hpp"

namespace kvbg {

struct DemoScenarioSummary {
    std::string id;
    std::string description;
    bool expected_clean = false;
    bool passed = false;
    std::size_t active_findings = 0;
    std::size_t suppressed_findings = 0;
    std::vector<std::string> rules_hit;
};

struct DemoResult {
    bool all_passed = false;
    bool all_12_rules_hit = false;
    std::size_t temp_files_created = 0;
    bool temp_dir_cleaned = true;
    std::vector<DemoScenarioSummary> scenarios;
    std::vector<std::pair<std::string, std::size_t>> rule_hit_counts;
};

DemoResult run_demo_suite();
std::string render_demo_text(const DemoResult& demo);
JsonValue render_demo_json(const DemoResult& demo);

}  // namespace kvbg
