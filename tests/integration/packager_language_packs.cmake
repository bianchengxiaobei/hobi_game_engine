if(NOT PACKAGER OR NOT ROOT)
    message(FATAL_ERROR "packager_language_packs requires PACKAGER and ROOT")
endif()

set(root "${ROOT}")
file(REMOVE_RECURSE "${root}")
file(MAKE_DIRECTORY "${root}/assets" "${root}/languages/en/assets" "${root}/languages/ja/assets")

file(WRITE "${root}/game.exe" "fake executable")
file(WRITE "${root}/assets/manifest.bytes" "BASE")
file(WRITE "${root}/base-l10n.json" "{\"hello\":\"Hello from base\"}")

set(en_locale "{\"schema\":1,\"tag\":\"en\",\"name\":\"English\",\"version\":\"1.0.0\",\"package\":\"sample_en\",\"root\":\"assets\"}")
set(en_table "{\"hello\":\"Hello\"}")
set(en_manifest "LANG_EN")
file(WRITE "${root}/languages/en/locale.json" "${en_locale}")
file(WRITE "${root}/languages/en/l10n.json" "${en_table}")
file(WRITE "${root}/languages/en/assets/manifest.bytes" "${en_manifest}")
file(SIZE "${root}/languages/en/locale.json" en_locale_size)
file(SIZE "${root}/languages/en/l10n.json" en_table_size)
file(SIZE "${root}/languages/en/assets/manifest.bytes" en_manifest_size)
file(SHA256 "${root}/languages/en/locale.json" en_locale_hash)
file(SHA256 "${root}/languages/en/l10n.json" en_table_hash)
file(SHA256 "${root}/languages/en/assets/manifest.bytes" en_manifest_hash)
file(WRITE "${root}/languages/en/files.json"
    "{\"files\":["
    "{\"path\":\"locale.json\",\"size\":${en_locale_size},\"sha256\":\"${en_locale_hash}\"},"
    "{\"path\":\"l10n.json\",\"size\":${en_table_size},\"sha256\":\"${en_table_hash}\"},"
    "{\"path\":\"assets/manifest.bytes\",\"size\":${en_manifest_size},\"sha256\":\"${en_manifest_hash}\"}"
    "]}")

set(ja_locale "{\"schema\":1,\"tag\":\"ja\",\"name\":\"Japanese\",\"version\":\"1.0.0\",\"package\":\"sample_ja\",\"root\":\"assets\"}")
set(ja_table "{\"hello\":\"こんにちは\"}")
set(ja_manifest "LANG_JA")
file(WRITE "${root}/languages/ja/locale.json" "${ja_locale}")
file(WRITE "${root}/languages/ja/l10n.json" "${ja_table}")
file(WRITE "${root}/languages/ja/assets/manifest.bytes" "${ja_manifest}")
file(SIZE "${root}/languages/ja/locale.json" ja_locale_size)
file(SIZE "${root}/languages/ja/l10n.json" ja_table_size)
file(SIZE "${root}/languages/ja/assets/manifest.bytes" ja_manifest_size)
file(SHA256 "${root}/languages/ja/locale.json" ja_locale_hash)
file(SHA256 "${root}/languages/ja/l10n.json" ja_table_hash)
file(SHA256 "${root}/languages/ja/assets/manifest.bytes" ja_manifest_hash)
file(WRITE "${root}/languages/ja/files.json"
    "{\"files\":["
    "{\"path\":\"locale.json\",\"size\":${ja_locale_size},\"sha256\":\"${ja_locale_hash}\"},"
    "{\"path\":\"l10n.json\",\"size\":${ja_table_size},\"sha256\":\"${ja_table_hash}\"},"
    "{\"path\":\"assets/manifest.bytes\",\"size\":${ja_manifest_size},\"sha256\":\"${ja_manifest_hash}\"}"
    "]}")

file(WRITE "${root}/languages.json"
    "{\"schema\":1,\"default\":\"en\",\"packs\":["
    "{\"tag\":\"en\",\"name\":\"English\",\"version\":\"1.0.0\",\"baseUrl\":\"https://example.invalid/languages/en\",\"size\":1},"
    "{\"tag\":\"ja\",\"name\":\"Japanese\",\"version\":\"1.0.0\",\"baseUrl\":\"\",\"size\":1}"
    "]}")

execute_process(
    COMMAND "${PACKAGER}"
        "--game=${root}/game.exe"
        "--assets=${root}/assets"
        "--output=${root}/output"
        "--package=sample"
        "--languages=${root}/languages"
        "--languages-json=${root}/languages.json"
        "--base-l10n=${root}/base-l10n.json"
        "--default-locale=en"
        "--remote-manifest=https://example.invalid/languages.json"
        --force
    RESULT_VARIABLE result
    OUTPUT_VARIABLE output
    ERROR_VARIABLE error)
if(NOT result EQUAL 0)
    message(FATAL_ERROR "packager rejected valid language packs: ${output}${error}")
endif()

foreach(path IN ITEMS
        "output/package.json"
        "output/languages.json"
        "output/l10n.json"
        "output/languages/en/locale.json"
        "output/languages/en/files.json"
        "output/languages/en/assets/manifest.bytes"
        "output/languages/ja/locale.json"
        "output/languages/ja/l10n.json")
    if(NOT EXISTS "${root}/${path}")
        message(FATAL_ERROR "packager did not produce ${path}")
    endif()
endforeach()

file(READ "${root}/output/l10n.json" base_l10n_json)
string(JSON base_hello GET "${base_l10n_json}" hello)
if(NOT base_hello STREQUAL "Hello from base")
    message(FATAL_ERROR "base l10n.json content mismatch: ${base_hello}")
endif()

file(READ "${root}/output/package.json" package_json)
string(JSON package_locale GET "${package_json}" locale)
string(JSON package_default GET "${package_json}" locale default)
string(JSON package_remote GET "${package_json}" locale remoteManifest)
string(JSON available_length LENGTH "${package_json}" locale available)
if(NOT package_default STREQUAL "en")
    message(FATAL_ERROR "package.json default locale mismatch: ${package_default}")
endif()
if(NOT package_remote STREQUAL "https://example.invalid/languages.json")
    message(FATAL_ERROR "package.json remote manifest mismatch: ${package_remote}")
endif()
if(NOT available_length EQUAL 2)
    message(FATAL_ERROR "package.json available locale count mismatch: ${available_length}")
endif()
string(JSON available_default GET "${package_json}" locale available 0)
string(JSON available_ja GET "${package_json}" locale available 1)
if(NOT available_default STREQUAL "en" OR NOT available_ja STREQUAL "ja")
    message(FATAL_ERROR "package.json available locales mismatch: ${available_default}, ${available_ja}")
endif()

file(READ "${root}/output/languages.json" languages_json)
string(JSON languages_default GET "${languages_json}" default)
string(JSON packs_length LENGTH "${languages_json}" packs)
string(JSON en_base_url GET "${languages_json}" packs 0 baseUrl)
string(JSON ja_tag GET "${languages_json}" packs 1 tag)
string(JSON ja_size GET "${languages_json}" packs 1 size)
if(NOT languages_default STREQUAL "en")
    message(FATAL_ERROR "languages.json default locale mismatch: ${languages_default}")
endif()
if(NOT packs_length EQUAL 2)
    message(FATAL_ERROR "languages.json pack count mismatch: ${packs_length}")
endif()
if(NOT en_base_url STREQUAL "https://example.invalid/languages/en")
    message(FATAL_ERROR "languages.json baseUrl mismatch: ${en_base_url}")
endif()
if(NOT ja_tag STREQUAL "ja")
    message(FATAL_ERROR "languages.json pack tag mismatch: ${ja_tag}")
endif()
math(EXPR ja_expected_size "${ja_locale_size} + ${ja_table_size} + ${ja_manifest_size}")
if(NOT ja_size EQUAL ja_expected_size)
    message(FATAL_ERROR "languages.json pack size mismatch: ${ja_size} != ${ja_expected_size}")
endif()

file(READ "${root}/output/run.bat" run_bat)
foreach(argument IN ITEMS
        "--default-locale=en"
        "--languages-root=%~dp0languages"
        "--language-settings=%~dp0language-settings.ini")
    string(FIND "${run_bat}" "${argument}" argument_position)
    if(argument_position EQUAL -1)
        message(FATAL_ERROR "run.bat is missing ${argument}: ${run_bat}")
    endif()
endforeach()

file(WRITE "${root}/languages/en/locale.json"
    "{\"schema\":1,\"tag\":\"fr\",\"name\":\"English\",\"version\":\"1.0.0\",\"package\":\"sample_en\",\"root\":\"assets\"}")
execute_process(
    COMMAND "${PACKAGER}"
        "--game=${root}/game.exe"
        "--assets=${root}/assets"
        "--output=${root}/invalid-output"
        "--package=sample"
        "--languages=${root}/languages"
        --force
    RESULT_VARIABLE invalid_result
    OUTPUT_VARIABLE invalid_output
    ERROR_VARIABLE invalid_error)
if(invalid_result EQUAL 0)
    message(FATAL_ERROR "packager accepted a mismatched locale tag: ${invalid_output}")
endif()
if(NOT invalid_error MATCHES "tag does not match")
    message(FATAL_ERROR "packager did not report the locale tag mismatch: ${invalid_error}")
endif()
if(EXISTS "${root}/invalid-output")
    message(FATAL_ERROR "packager left an invalid output directory")
endif()

file(WRITE "${root}/bad-base-l10n.json" "{\"hello\":1}")
execute_process(
    COMMAND "${PACKAGER}"
        "--game=${root}/game.exe"
        "--assets=${root}/assets"
        "--output=${root}/invalid-l10n-output"
        "--package=sample"
        "--base-l10n=${root}/bad-base-l10n.json"
        --force
    RESULT_VARIABLE invalid_l10n_result
    OUTPUT_VARIABLE invalid_l10n_output
    ERROR_VARIABLE invalid_l10n_error)
if(invalid_l10n_result EQUAL 0)
    message(FATAL_ERROR "packager accepted a non-string base l10n table: ${invalid_l10n_output}")
endif()
if(NOT invalid_l10n_error MATCHES "non-empty keys to strings")
    message(FATAL_ERROR "packager did not report the invalid base l10n table: ${invalid_l10n_error}")
endif()
if(EXISTS "${root}/invalid-l10n-output")
    message(FATAL_ERROR "packager left an invalid l10n output directory")
endif()

file(REMOVE_RECURSE "${root}")