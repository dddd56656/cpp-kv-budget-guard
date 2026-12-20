#include <filesystem>
#include <iostream>
#include <string>
#include <string_view>
#include <vector>

#include "kvbg/auditor.hpp"
#include "kvbg/calculator.hpp"
#include "kvbg/demo.hpp"
#include "kvbg/json.hpp"
#include "kvbg/model.hpp"
#include "kvbg/policy.hpp"
#include "kvbg/reporter.hpp"

namespace {

void print_usage() {
    std::cout
        << "kvbg " << kvbg::kVersion
        << " - offline LLM KV-cache, PagedAttention, and Roofline budget auditor\n"
        << "Usage:\n"
        << "  kvbg --version\n"
        << "  kvbg rules [--format text|json]\n"
        << "  kvbg estimate <profile.json> [--format text|json]\n"
        << "  kvbg audit <profile.json> [--policy p.json] [--as-of YYYY-MM-DD] [--format text|json|sarif|md] [--strict]\n"
        << "  kvbg diff-plan <base.json> <candidate.json> [--policy p.json] [--as-of YYYY-MM-DD] [--format text|json] [--strict]\n"
        << "  kvbg demo [--format text|json]\n";
}

std::string sanitize_uri(const std::string& raw_path) {
    namespace fs = std::filesystem;
    const fs::path p(raw_path);
    const std::string base = p.filename().generic_string();
    return base.empty() ? p.generic_string() : base;
}

bool take_flag_value(int argc, char** argv, int& i, std::string& out, const char* flag_name) {
    if (i + 1 >= argc) {
        std::cerr << "error: missing value for option " << flag_name << "\n";
        return false;
    }
    out = argv[++i];
    return true;
}

int cmd_rules(int argc, char** argv) {
    std::string format = "text";
    for (int i = 2; i < argc; ++i) {
        const std::string_view arg(argv[i]);
        if (arg == "--format") {
            if (!take_flag_value(argc, argv, i, format, "--format")) return 1;
        } else {
            std::cerr << "error: unknown option '" << arg << "' for rules\n";
            return 1;
        }
    }
    if (format == "text") {
        std::cout << kvbg::render_rules_text();
        return 0;
    }
    if (format == "json") {
        std::cout << kvbg::json_stringify(kvbg::render_rules_json()) << "\n";
        return 0;
    }
    std::cerr << "error: unsupported format '" << format << "' (expected text|json)\n";
    return 1;
}

int cmd_estimate(int argc, char** argv) {
    std::string format = "text";
    std::vector<std::string> pos;
    for (int i = 2; i < argc; ++i) {
        const std::string_view arg(argv[i]);
        if (arg == "--format") {
            if (!take_flag_value(argc, argv, i, format, "--format")) return 1;
        } else if (!arg.empty() && arg[0] == '-') {
            std::cerr << "error: unknown option '" << arg << "' for estimate\n";
            return 1;
        } else {
            pos.emplace_back(arg);
        }
    }
    if (pos.size() != 1) {
        std::cerr << "error: estimate requires exactly one <profile.json> path\n";
        return 1;
    }
    if (format != "text" && format != "json") {
        std::cerr << "error: unsupported format '" << format << "' (expected text|json)\n";
        return 1;
    }
    const auto loaded = kvbg::load_profile_from_file(pos[0]);
    if (!loaded.ok) {
        std::cerr << "error: " << loaded.error << "\n";
        return 1;
    }
    const auto est = kvbg::estimate_profile(loaded.profile);
    if (format == "json") {
        std::cout << kvbg::json_stringify(kvbg::render_estimate_json(loaded.profile, est)) << "\n";
    } else {
        std::cout << kvbg::render_estimate_text(loaded.profile, est);
    }
    return 0;
}

int cmd_audit(int argc, char** argv) {
    std::string format = "text";
    std::string policy_path;
    std::string as_of;
    bool strict = false;
    std::vector<std::string> pos;

    for (int i = 2; i < argc; ++i) {
        const std::string_view arg(argv[i]);
        if (arg == "--format") {
            if (!take_flag_value(argc, argv, i, format, "--format")) return 1;
        } else if (arg == "--policy") {
            if (!take_flag_value(argc, argv, i, policy_path, "--policy")) return 1;
        } else if (arg == "--as-of") {
            if (!take_flag_value(argc, argv, i, as_of, "--as-of")) return 1;
        } else if (arg == "--strict") {
            strict = true;
        } else if (!arg.empty() && arg[0] == '-') {
            std::cerr << "error: unknown option '" << arg << "' for audit\n";
            return 1;
        } else {
            pos.emplace_back(arg);
        }
    }
    if (pos.size() != 1) {
        std::cerr << "error: audit requires exactly one <profile.json> path\n";
        return 1;
    }
    if (format != "text" && format != "json" && format != "sarif" && format != "md") {
        std::cerr << "error: unsupported format '" << format
                  << "' (expected text|json|sarif|md)\n";
        return 1;
    }
    if (as_of.empty()) {
        as_of = kvbg::current_utc_date();
    } else if (!kvbg::is_valid_iso_date(as_of)) {
        std::cerr << "error: invalid --as-of date '" << as_of << "' (expected YYYY-MM-DD)\n";
        return 1;
    }

    kvbg::Policy policy;
    if (!policy_path.empty()) {
        const auto pol_res = kvbg::load_policy_from_file(policy_path);
        if (!pol_res.ok) {
            std::cerr << "error: " << pol_res.error << "\n";
            return 1;
        }
        policy = pol_res.policy;
    }

    const auto loaded = kvbg::load_profile_from_file(pos[0]);
    if (!loaded.ok) {
        std::cerr << "error: " << loaded.error << "\n";
        return 1;
    }
    const auto audit =
        kvbg::audit_profile(loaded.profile, policy, as_of, sanitize_uri(pos[0]));

    if (format == "text") {
        std::cout << kvbg::render_audit_text(audit);
    } else if (format == "json") {
        std::cout << kvbg::json_stringify(kvbg::render_audit_json(audit)) << "\n";
    } else if (format == "sarif") {
        std::cout << kvbg::json_stringify(kvbg::render_audit_sarif(audit)) << "\n";
    } else {
        std::cout << kvbg::render_audit_markdown(audit);
    }
    return kvbg::compute_audit_exit_code(audit, strict);
}

int cmd_diff_plan(int argc, char** argv) {
    std::string format = "text";
    std::string policy_path;
    std::string as_of;
    bool strict = false;
    std::vector<std::string> pos;

    for (int i = 2; i < argc; ++i) {
        const std::string_view arg(argv[i]);
        if (arg == "--format") {
            if (!take_flag_value(argc, argv, i, format, "--format")) return 1;
        } else if (arg == "--policy") {
            if (!take_flag_value(argc, argv, i, policy_path, "--policy")) return 1;
        } else if (arg == "--as-of") {
            if (!take_flag_value(argc, argv, i, as_of, "--as-of")) return 1;
        } else if (arg == "--strict") {
            strict = true;
        } else if (!arg.empty() && arg[0] == '-') {
            std::cerr << "error: unknown option '" << arg << "' for diff-plan\n";
            return 1;
        } else {
            pos.emplace_back(arg);
        }
    }
    if (pos.size() != 2) {
        std::cerr << "error: diff-plan requires <base.json> and <candidate.json>\n";
        return 1;
    }
    if (format != "text" && format != "json") {
        std::cerr << "error: unsupported format '" << format << "' (expected text|json)\n";
        return 1;
    }
    if (as_of.empty()) {
        as_of = kvbg::current_utc_date();
    } else if (!kvbg::is_valid_iso_date(as_of)) {
        std::cerr << "error: invalid --as-of date '" << as_of << "' (expected YYYY-MM-DD)\n";
        return 1;
    }

    kvbg::Policy policy;
    if (!policy_path.empty()) {
        const auto pol_res = kvbg::load_policy_from_file(policy_path);
        if (!pol_res.ok) {
            std::cerr << "error: " << pol_res.error << "\n";
            return 1;
        }
        policy = pol_res.policy;
    }

    const auto base_loaded = kvbg::load_profile_from_file(pos[0]);
    if (!base_loaded.ok) {
        std::cerr << "error: " << base_loaded.error << "\n";
        return 1;
    }
    const auto cand_loaded = kvbg::load_profile_from_file(pos[1]);
    if (!cand_loaded.ok) {
        std::cerr << "error: " << cand_loaded.error << "\n";
        return 1;
    }

    const auto base_audit =
        kvbg::audit_profile(base_loaded.profile, policy, as_of, sanitize_uri(pos[0]));
    const auto cand_audit =
        kvbg::audit_profile(cand_loaded.profile, policy, as_of, sanitize_uri(pos[1]));
    const auto diff = kvbg::diff_plans(base_audit, cand_audit);

    if (format == "json") {
        std::cout << kvbg::json_stringify(kvbg::render_diff_json(diff)) << "\n";
    } else {
        std::cout << kvbg::render_diff_text(diff);
    }
    return kvbg::compute_diff_exit_code(diff, strict);
}

int cmd_demo(int argc, char** argv) {
    std::string format = "text";
    for (int i = 2; i < argc; ++i) {
        const std::string_view arg(argv[i]);
        if (arg == "--format") {
            if (!take_flag_value(argc, argv, i, format, "--format")) return 1;
        } else {
            std::cerr << "error: unknown option '" << arg << "' for demo\n";
            return 1;
        }
    }
    if (format != "text" && format != "json") {
        std::cerr << "error: unsupported format '" << format << "' (expected text|json)\n";
        return 1;
    }
    const auto demo = kvbg::run_demo_suite();
    if (format == "json") {
        std::cout << kvbg::json_stringify(kvbg::render_demo_json(demo)) << "\n";
    } else {
        std::cout << kvbg::render_demo_text(demo);
    }
    return demo.all_passed ? 0 : 2;
}

}  // namespace

int main(int argc, char** argv) {
    if (argc < 2) {
        print_usage();
        return 1;
    }
    const std::string_view cmd(argv[1]);
    if (cmd == "--version" || cmd == "-V") {
        if (argc != 2) {
            std::cerr << "error: unexpected arguments after --version\n";
            return 1;
        }
        std::cout << kvbg::kToolName << " " << kvbg::kVersion << "\n";
        return 0;
    }
    if (cmd == "--help" || cmd == "-h") {
        print_usage();
        return 0;
    }
    if (cmd == "rules") return cmd_rules(argc, argv);
    if (cmd == "estimate") return cmd_estimate(argc, argv);
    if (cmd == "audit") return cmd_audit(argc, argv);
    if (cmd == "diff-plan") return cmd_diff_plan(argc, argv);
    if (cmd == "demo") return cmd_demo(argc, argv);

    std::cerr << "error: unknown command '" << cmd << "'\n";
    print_usage();
    return 1;
}
