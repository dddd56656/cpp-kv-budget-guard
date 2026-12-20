cmake_minimum_required(VERSION 3.20)

if(NOT DEFINED KVBG_BIN OR NOT DEFINED SOURCE_DIR OR NOT DEFINED WORK_DIR)
    message(FATAL_ERROR "KVBG_BIN, SOURCE_DIR, and WORK_DIR must be defined")
endif()

file(REMOVE_RECURSE "${WORK_DIR}")
file(MAKE_DIRECTORY "${WORK_DIR}")

set(SMOKE_PASS 0)

function(run_expect name expected_rc expected_substr)
    execute_process(
        COMMAND ${ARGN}
        RESULT_VARIABLE rc
        OUTPUT_VARIABLE out
        ERROR_VARIABLE err
    )
    if(NOT "${rc}" STREQUAL "${expected_rc}")
        message(FATAL_ERROR "Smoke test '${name}' expected exit ${expected_rc}, got ${rc}\nSTDOUT:\n${out}\nSTDERR:\n${err}")
    endif()
    set(combined "${out}\n${err}")
    if(NOT "${expected_substr}" STREQUAL "")
        string(FIND "${combined}" "${expected_substr}" idx)
        if(idx EQUAL -1)
            message(FATAL_ERROR "Smoke test '${name}' missing expected substring '${expected_substr}'\nOUTPUT:\n${combined}")
        endif()
    endif()
    math(EXPR _p "${SMOKE_PASS} + 1")
    set(SMOKE_PASS ${_p} PARENT_SCOPE)
    message(STATUS "[PASS] ${name} (exit=${rc})")
endfunction()

run_expect("version" 0 "kvbg 0.1.0" "${KVBG_BIN}" --version)
run_expect("rules_text" 0 "KBG012" "${KVBG_BIN}" rules --format text)
run_expect("rules_json" 0 "\"KBG001\"" "${KVBG_BIN}" rules --format json)
run_expect("demo_text" 0 "all_12_rules_hit=true" "${KVBG_BIN}" demo --format text)
run_expect("demo_json" 0 "\"all_passed\": true" "${KVBG_BIN}" demo --format json)

run_expect("estimate_clean" 0 "max_batch_size" "${KVBG_BIN}" estimate "${SOURCE_DIR}/examples/clean/unified_36gb_gqa_q4.json" --format json)
run_expect("audit_clean_unified" 0 "error=0, warning=0" "${KVBG_BIN}" audit "${SOURCE_DIR}/examples/clean/unified_36gb_gqa_q4.json" --strict)
run_expect("audit_clean_mla" 0 "error=0, warning=0" "${KVBG_BIN}" audit "${SOURCE_DIR}/examples/clean/mla_hybrid_fp8.json" --strict)

run_expect("audit_all_rules_json" 2 "KBG010" "${KVBG_BIN}" audit "${SOURCE_DIR}/examples/vulnerable/all_rules.json" --format json --strict)
run_expect("audit_all_rules_sarif_policy" 2 "sarif-2.1.0.json" "${KVBG_BIN}" audit "${SOURCE_DIR}/examples/vulnerable/all_rules.json" --policy "${SOURCE_DIR}/examples/policy.json" --as-of 2026-12-20 --format sarif --strict)
run_expect("audit_all_rules_md_policy" 2 "KBG011" "${KVBG_BIN}" audit "${SOURCE_DIR}/examples/vulnerable/all_rules.json" --policy "${SOURCE_DIR}/examples/policy.json" --as-of 2026-12-20 --format md --strict)
run_expect("audit_overflow_geom" 2 "\"u64_overflow\": true" "${KVBG_BIN}" audit "${SOURCE_DIR}/examples/vulnerable/overflow_and_geometry.json" --format json --strict)

run_expect("diff_regressed" 2 "\"verdict\": \"regressed\"" "${KVBG_BIN}" diff-plan "${SOURCE_DIR}/examples/clean/unified_36gb_gqa_q4.json" "${SOURCE_DIR}/examples/vulnerable/oom_unified_uncompressed.json" --format json --strict)
run_expect("diff_improved" 0 "\"verdict\": \"improved\"" "${KVBG_BIN}" diff-plan "${SOURCE_DIR}/examples/vulnerable/oom_unified_uncompressed.json" "${SOURCE_DIR}/examples/clean/unified_36gb_gqa_q4.json" --format json --strict)

# Error-path cases (must exit 1).
run_expect("missing_file" 1 "cannot access file" "${KVBG_BIN}" audit "${WORK_DIR}/does_not_exist.json")
run_expect("bad_flag" 1 "unknown option" "${KVBG_BIN}" rules --bogus)
run_expect("bad_as_of" 1 "invalid --as-of" "${KVBG_BIN}" audit "${SOURCE_DIR}/examples/clean/unified_36gb_gqa_q4.json" --as-of 2026-02-29)

file(WRITE "${WORK_DIR}/dup_key.json" "{\"name\":\"a\",\"name\":\"b\"}")
run_expect("dup_key_json" 1 "duplicate key" "${KVBG_BIN}" audit "${WORK_DIR}/dup_key.json")

file(WRITE "${WORK_DIR}/trailing.json" "{\"name\":\"a\"} 123")
run_expect("trailing_json" 1 "trailing tokens" "${KVBG_BIN}" audit "${WORK_DIR}/trailing.json")

string(REPEAT "[" 70 OPEN_BR)
string(REPEAT "]" 70 CLOSE_BR)
file(WRITE "${WORK_DIR}/deep.json" "${OPEN_BR}${CLOSE_BR}")
run_expect("deep_nesting_json" 1 "nesting depth" "${KVBG_BIN}" audit "${WORK_DIR}/deep.json")

# Oversized JSON (> 4 MiB).
string(REPEAT "A" 1024 KB_PAD)
set(BIG_PARTS "")
foreach(_i RANGE 1 4200)
    string(APPEND BIG_PARTS "${KB_PAD}")
endforeach()
file(WRITE "${WORK_DIR}/oversized.json" "{\"name\":\"${BIG_PARTS}\"}")
run_expect("oversized_json" 1 "exceeds maximum allowed size" "${KVBG_BIN}" audit "${WORK_DIR}/oversized.json")

file(REMOVE_RECURSE "${WORK_DIR}")
message(STATUS "kvbg_cli_smoke: passed=${SMOKE_PASS}, failed=0")
