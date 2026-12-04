if(NOT DEFINED CLI OR NOT EXISTS "${CLI}")
    message(FATAL_ERROR "hobi_cli executable is missing: ${CLI}")
endif()
if(NOT DEFINED PACKAGER OR NOT EXISTS "${PACKAGER}")
    message(FATAL_ERROR "hbn_packager executable is missing: ${PACKAGER}")
endif()
if(NOT DEFINED GAME OR NOT EXISTS "${GAME}")
    message(FATAL_ERROR "test game executable is missing: ${GAME}")
endif()
if(NOT DEFINED WORK_DIR)
    message(FATAL_ERROR "WORK_DIR is required")
endif()

file(REMOVE_RECURSE "${WORK_DIR}")
file(MAKE_DIRECTORY "${WORK_DIR}/factory/assets" "${WORK_DIR}/factory/scenes")
file(WRITE "${WORK_DIR}/factory/assets/manifest.bytes" "BASE")
file(WRITE "${WORK_DIR}/factory/scenes/main.hbnscene" "{\"schema\":1}\n")
file(WRITE "${WORK_DIR}/factory/base-l10n.json" "{\"hello\":\"Hello\"}")
execute_process(
    COMMAND "${PACKAGER}"
        "--game=${GAME}"
        "--assets=${WORK_DIR}/factory/assets"
        "--output=${WORK_DIR}/factory/package"
        --package=locale_fixture
        "--scene=${WORK_DIR}/factory/scenes/main.hbnscene"
        "--base-l10n=${WORK_DIR}/factory/base-l10n.json"
        --default-locale=en
        --force
    RESULT_VARIABLE package_result
    OUTPUT_VARIABLE package_output
    ERROR_VARIABLE package_error)
if(NOT package_result EQUAL 0)
    message(FATAL_ERROR "locale package fixture failed: ${package_output}${package_error}")
endif()
if(NOT EXISTS "${WORK_DIR}/factory/package/l10n.json")
    message(FATAL_ERROR "locale package fixture is missing l10n.json")
endif()

execute_process(
    COMMAND "${CLI}" package verify
        "--dir=${WORK_DIR}/factory/package"
        --json
    RESULT_VARIABLE verify_result
    OUTPUT_VARIABLE verify_output
    ERROR_VARIABLE verify_error)
if(NOT verify_result EQUAL 0)
    message(FATAL_ERROR "localized package verify failed (${verify_result}): ${verify_output}${verify_error}")
endif()
if(NOT verify_output MATCHES "\"defaultLocale\":\"en\"")
    message(FATAL_ERROR "package verify did not report the default locale: ${verify_output}")
endif()
if(NOT verify_output MATCHES "\"localizationValid\":true")
    message(FATAL_ERROR "package verify did not validate localization: ${verify_output}")
endif()

set(pack_root "${WORK_DIR}/factory/package/languages/en")
file(MAKE_DIRECTORY "${pack_root}/assets")
file(WRITE "${pack_root}/locale.json" "{\"schema\":1,\"tag\":\"en\"}\n")
file(WRITE "${pack_root}/l10n.json" "{\"hello\":\"Hello\"}\n")
file(WRITE "${pack_root}/assets/manifest.bytes" "PACK")
file(SIZE "${pack_root}/locale.json" pack_locale_size)
file(SIZE "${pack_root}/l10n.json" pack_table_size)
file(SIZE "${pack_root}/assets/manifest.bytes" pack_manifest_size)
file(SHA256 "${pack_root}/locale.json" pack_locale_hash)
file(SHA256 "${pack_root}/l10n.json" pack_table_hash)
file(SHA256 "${pack_root}/assets/manifest.bytes" pack_manifest_hash)
file(WRITE "${pack_root}/files.json"
    "{\"files\":["
    "{\"path\":\"locale.json\",\"size\":${pack_locale_size},\"sha256\":\"${pack_locale_hash}\"},"
    "{\"path\":\"l10n.json\",\"size\":${pack_table_size},\"sha256\":\"${pack_table_hash}\"},"
    "{\"path\":\"assets/manifest.bytes\",\"size\":${pack_manifest_size},\"sha256\":\"${pack_manifest_hash}\"}"
    "]}")
file(WRITE "${WORK_DIR}/factory/package/languages.json" "{\n"
    "  \"schema\": 1,\n"
    "  \"default\": \"en\",\n"
    "  \"packs\": [{\"tag\": \"en\", \"name\": \"English\", \"version\": \"1.0.0\", \"size\": 123}]\n"
    "}\n")
execute_process(
    COMMAND "${CLI}" package verify
        "--dir=${WORK_DIR}/factory/package"
        --json
    RESULT_VARIABLE pack_result
    OUTPUT_VARIABLE pack_output
    ERROR_VARIABLE pack_error)
if(NOT pack_result EQUAL 0)
    message(FATAL_ERROR "localized package verify with a language pack failed (${pack_result}): ${pack_output}${pack_error}")
endif()
if(NOT pack_output MATCHES "\"languagePacks\":1")
    message(FATAL_ERROR "package verify did not count the language pack: ${pack_output}")
endif()
if(NOT pack_output MATCHES "\"languageFiles\":3")
    message(FATAL_ERROR "package verify did not count language pack files: ${pack_output}")
endif()
file(REMOVE "${pack_root}/l10n.json")
execute_process(
    COMMAND "${CLI}" package verify
        "--dir=${WORK_DIR}/factory/package"
        --json
    RESULT_VARIABLE incomplete_result
    OUTPUT_VARIABLE incomplete_output
    ERROR_VARIABLE incomplete_error)
if(incomplete_result EQUAL 0)
    message(FATAL_ERROR "package verify accepted an incomplete language pack")
endif()
if(NOT incomplete_output MATCHES "language pack is incomplete: en")
    message(FATAL_ERROR "package verify did not report the incomplete language pack: ${incomplete_output}${incomplete_error}")
endif()
file(WRITE "${pack_root}/l10n.json" "{\"hello\":\"Hello\"}\n")
file(WRITE "${pack_root}/l10n.json" "{\"hello\":\"Hello!\"}\n")
execute_process(
    COMMAND "${CLI}" package verify
        "--dir=${WORK_DIR}/factory/package"
        --json
    RESULT_VARIABLE corrupt_result
    OUTPUT_VARIABLE corrupt_output
    ERROR_VARIABLE corrupt_error)
if(corrupt_result EQUAL 0)
    message(FATAL_ERROR "package verify accepted a corrupted language pack")
endif()
if(NOT corrupt_output MATCHES "language pack file size does not match: en/l10n.json")
    message(FATAL_ERROR "package verify did not report the corrupted language pack: ${corrupt_output}${corrupt_error}")
endif()
file(WRITE "${pack_root}/l10n.json" "{\"hello\":\"Hello\"}\n")

set(report "${WORK_DIR}/run.json")
execute_process(
    COMMAND "${CLI}" package run
        "--dir=${WORK_DIR}/factory/package"
        --frames=2
        "--report-json=${report}"
        --language=en
        --default-locale=en
        --headless
        --json
    RESULT_VARIABLE result
    OUTPUT_VARIABLE output
    ERROR_VARIABLE error)
if(NOT result EQUAL 0)
    message(FATAL_ERROR "package run --language failed (${result}): ${output}${error}")
endif()
if(NOT output MATCHES "\"exitCode\":0")
    message(FATAL_ERROR "package run --language did not report success: ${output}")
endif()
if(NOT output MATCHES "\"language\":\"en\"")
    message(FATAL_ERROR "package run did not forward --language: ${output}")
endif()
if(NOT output MATCHES "\"defaultLocale\":\"en\"")
    message(FATAL_ERROR "package run did not forward --default-locale: ${output}")
endif()

file(READ "${report}" report_text)
if(NOT report_text MATCHES "\"language\":\"en\"")
    message(FATAL_ERROR "run report did not receive --language: ${report_text}")
endif()
if(NOT report_text MATCHES "\"defaultLocale\":\"en\"")
    message(FATAL_ERROR "run report did not receive --default-locale: ${report_text}")
endif()

file(WRITE "${WORK_DIR}/factory/package/l10n.json" "{\"hello\":1}")
execute_process(
    COMMAND "${CLI}" package verify
        "--dir=${WORK_DIR}/factory/package"
        --json
    RESULT_VARIABLE invalid_result
    OUTPUT_VARIABLE invalid_output
    ERROR_VARIABLE invalid_error)
if(invalid_result EQUAL 0)
    message(FATAL_ERROR "package verify accepted an invalid l10n.json")
endif()
if(NOT invalid_output MATCHES "l10n.json must map non-empty keys to strings")
    message(FATAL_ERROR "package verify did not report the invalid l10n.json: ${invalid_output}${invalid_error}")
endif()

message(STATUS "cli package locale passed: ${WORK_DIR}")