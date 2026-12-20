#pragma once

#include <string>

#include "kvbg/auditor.hpp"
#include "kvbg/calculator.hpp"
#include "kvbg/json.hpp"
#include "kvbg/model.hpp"

namespace kvbg {

constexpr const char* kVersion = "0.1.0";
constexpr const char* kToolName = "kvbg";
constexpr const char* kSarifSchema = "https://json.schemastore.org/sarif-2.1.0.json";

std::string render_rules_text();
JsonValue render_rules_json();

std::string render_estimate_text(const Profile& profile, const EstimateReport& est);
JsonValue render_estimate_json(const Profile& profile, const EstimateReport& est);

std::string render_audit_text(const AuditResult& result);
JsonValue render_audit_json(const AuditResult& result);
JsonValue render_audit_sarif(const AuditResult& result);
std::string render_audit_markdown(const AuditResult& result);

std::string render_diff_text(const DiffPlanResult& diff);
JsonValue render_diff_json(const DiffPlanResult& diff);

}  // namespace kvbg
