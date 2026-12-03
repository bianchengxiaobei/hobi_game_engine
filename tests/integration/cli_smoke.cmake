if(NOT DEFINED CLI OR NOT EXISTS "${CLI}")
    message(FATAL_ERROR "hobi_cli executable is missing: ${CLI}")
endif()
if(NOT DEFINED WORK_DIR)
    message(FATAL_ERROR "WORK_DIR is required")
endif()

file(REMOVE_RECURSE "${WORK_DIR}")
file(MAKE_DIRECTORY "${WORK_DIR}")
set(project "${WORK_DIR}/Demo")

function(run_cli output_variable)
    execute_process(
        COMMAND "${CLI}" ${ARGN}
        RESULT_VARIABLE result
        OUTPUT_VARIABLE output
        ERROR_VARIABLE error
        OUTPUT_STRIP_TRAILING_WHITESPACE
        ERROR_STRIP_TRAILING_WHITESPACE)
    if(NOT result EQUAL 0)
        message(FATAL_ERROR "hobi_cli failed (${result}): ${ARGN}\n${output}\n${error}")
    endif()
    set("${output_variable}" "${output}" PARENT_SCOPE)
endfunction()

function(run_cli_fail expected_exit output_variable)
    execute_process(
        COMMAND "${CLI}" ${ARGN}
        RESULT_VARIABLE result
        OUTPUT_VARIABLE output
        ERROR_VARIABLE error
        OUTPUT_STRIP_TRAILING_WHITESPACE
        ERROR_STRIP_TRAILING_WHITESPACE)
    if(result EQUAL 0)
        message(FATAL_ERROR "hobi_cli unexpectedly succeeded: ${ARGN}\n${output}\n${error}")
    endif()
    if(NOT result EQUAL ${expected_exit})
        message(FATAL_ERROR "hobi_cli exited ${result}, expected ${expected_exit}: ${ARGN}\n${output}\n${error}")
    endif()
    set("${output_variable}" "${output}" PARENT_SCOPE)
endfunction()

get_filename_component(cli_dir "${CLI}" DIRECTORY)
set(generated_toolchain "${cli_dir}/hobi_toolchain.json")
if(NOT EXISTS "${generated_toolchain}")
    message(FATAL_ERROR "hobi_toolchain.json was not generated next to hobi_cli.exe")
endif()
file(READ "${generated_toolchain}" generated_toolchain_text)
if(NOT generated_toolchain_text MATCHES "\"engineVersion\"")
    message(FATAL_ERROR "generated toolchain is missing engineVersion: ${generated_toolchain_text}")
endif()
if(NOT generated_toolchain_text MATCHES "\"renderer\"")
    message(FATAL_ERROR "generated toolchain is missing renderer: ${generated_toolchain_text}")
endif()

file(TO_CMAKE_PATH "${CLI}" cli_path)
file(TO_CMAKE_PATH "${WORK_DIR}" work_path)
file(WRITE "${WORK_DIR}/smoke_toolchain.json"
    "{\"schema\":1,\"engineVersion\":\"0.1.0\",\"buildDir\":\"${work_path}\",\"game\":\"${cli_path}\",\"packager\":\"${cli_path}\",\"editor\":\"${cli_path}\",\"renderer\":\"stub\"}\n")

run_cli(schema_output schema --json)
if(NOT schema_output MATCHES "\"project.info\"")
    message(FATAL_ERROR "schema output is missing project.info: ${schema_output}")
endif()
if(NOT schema_output MATCHES "\"script.build\"")
    message(FATAL_ERROR "schema output is missing script.build: ${schema_output}")
endif()
if(NOT schema_output MATCHES "\"name\":\"run\"")
    message(FATAL_ERROR "schema output is missing run: ${schema_output}")
endif()

run_cli(new_output project new "${project}" --name Demo --json)
if(NOT EXISTS "${project}/hobi.project.json")
    message(FATAL_ERROR "project new did not create hobi.project.json")
endif()
if(NOT EXISTS "${project}/scenes/main.hbnscene")
    message(FATAL_ERROR "project new did not create the default scene")
endif()
if(NOT EXISTS "${project}/scripts/Game.Scripts.csproj")
    message(FATAL_ERROR "project new did not create the sample script project")
endif()
if(NOT EXISTS "${project}/plans/main.jsonl")
    message(FATAL_ERROR "project new did not create the template batch plan")
endif()
if(NOT EXISTS "${project}/build/windows/Demo/0.1.0/manifest.bytes")
    message(FATAL_ERROR "project new did not create the template asset package")
endif()

run_cli(template_batch_output batch "${project}/plans/main.jsonl" --project "${project}" --json)
if(NOT template_batch_output MATCHES "\"saved\":true")
    message(FATAL_ERROR "template batch plan did not save: ${template_batch_output}")
endif()
if(NOT template_batch_output MATCHES "\"applied\":1")
    message(FATAL_ERROR "template batch plan did not apply one command: ${template_batch_output}")
endif()
run_cli(template_list_output entity list --project "${project}" --json)
if(NOT template_list_output MATCHES "BatchMarker")
    message(FATAL_ERROR "template batch plan entity is missing: ${template_list_output}")
endif()

if(SCRIPTING_AVAILABLE)
    run_cli(script_build_output script build --project "${project}" --json)
    if(NOT script_build_output MATCHES "\"success\":true")
        message(FATAL_ERROR "template script build failed: ${script_build_output}")
    endif()
endif()

run_cli(info_output project info --project "${project}" --json)
if(NOT info_output MATCHES "\"loaded\":true")
    message(FATAL_ERROR "project info did not discover the generated toolchain: ${info_output}")
endif()

run_cli(doctor_output project doctor --project "${project}"
    --toolchain "${WORK_DIR}/smoke_toolchain.json" --json)
if(NOT doctor_output MATCHES "\"ok\":true")
    message(FATAL_ERROR "project doctor failed: ${doctor_output}")
endif()

run_cli(validate_output project validate --project "${project}"
    --toolchain "${WORK_DIR}/smoke_toolchain.json" --json)
if(NOT validate_output MATCHES "\"ok\":true")
    message(FATAL_ERROR "project validate failed: ${validate_output}")
endif()

run_cli(describe_output scene describe --project "${project}" --components=types --json)
if(NOT describe_output MATCHES "\"entities\"")
    message(FATAL_ERROR "scene describe output is missing entities: ${describe_output}")
endif()

file(WRITE "${WORK_DIR}/components.json" "{\"Camera\":{\"priority\":3}}\n")
run_cli(create_output entity create --project "${project}" --name SmokeCube
    --position "0,1,0" --components-file "${WORK_DIR}/components.json" --json)
if(NOT create_output MATCHES "\"command\":\"entity.create\"")
    message(FATAL_ERROR "entity create output is not a CLI envelope: ${create_output}")
endif()

run_cli(schema_component_output component schema --type Camera --json)
if(NOT schema_component_output MATCHES "\"supported\":true")
    message(FATAL_ERROR "component schema did not report Camera supported: ${schema_component_output}")
endif()

file(WRITE "${WORK_DIR}/plan.jsonl"
    "{\"cmd\":\"entity.create\",\"args\":{\"name\":\"BatchCube\"}}\n")

run_cli(dry_batch_output batch "${WORK_DIR}/plan.jsonl" --project "${project}" --dry-run --json)
if(NOT dry_batch_output MATCHES "\"dryRun\":true")
    message(FATAL_ERROR "batch dry-run did not report dryRun: ${dry_batch_output}")
endif()
if(NOT dry_batch_output MATCHES "\"saved\":false")
    message(FATAL_ERROR "batch dry-run saved the scene: ${dry_batch_output}")
endif()

run_cli(batch_output batch "${WORK_DIR}/plan.jsonl" --project "${project}" --json)
if(NOT batch_output MATCHES "\"saved\":true")
    message(FATAL_ERROR "batch did not save the scene: ${batch_output}")
endif()

run_cli(list_output entity list --project "${project}" --json)
if(NOT list_output MATCHES "BatchCube")
    message(FATAL_ERROR "batch-created entity is missing from entity list: ${list_output}")
endif()

run_cli(save_output scene save --project "${project}" --json)
if(NOT save_output MATCHES "\"command\":\"scene.save\"")
    message(FATAL_ERROR "scene save output is not a CLI envelope: ${save_output}")
endif()

if(SCRIPTING_AVAILABLE)
    run_cli(run_dry_output run --project "${project}" --frames=2 --dry-run --json)
    if(NOT run_dry_output MATCHES "\"executed\":false")
        message(FATAL_ERROR "run dry-run executed the session: ${run_dry_output}")
    endif()

    run_cli(run_output run --project "${project}" --frames=2 --json)
    if(NOT run_output MATCHES "\"command\":\"run\"")
        message(FATAL_ERROR "run output is not a CLI envelope: ${run_output}")
    endif()
    if(NOT run_output MATCHES "\"errors\":\\[\\]")
        message(FATAL_ERROR "run output contains errors: ${run_output}")
    endif()
    if(NOT run_output MATCHES "\"frames\":2")
        message(FATAL_ERROR "run output has the wrong frame count: ${run_output}")
    endif()
    if(NOT run_output MATCHES "\"active\":2")
        message(FATAL_ERROR "template scripts were not active: ${run_output}")
    endif()
    if(NOT run_output MATCHES "\"objects\":1")
        message(FATAL_ERROR "template cube was not resolved for rendering: ${run_output}")
    endif()
    if(NOT run_output MATCHES "\"features\":")
        message(FATAL_ERROR "run output is missing features: ${run_output}")
    endif()
    if(NOT EXISTS "${project}/build/hobi_cli/run.json")
        message(FATAL_ERROR "run did not write build/hobi_cli/run.json")
    endif()
endif()

set(script_project "${WORK_DIR}/ScriptDemo")
file(MAKE_DIRECTORY "${script_project}/scripts")
file(WRITE "${script_project}/scripts/demo.csproj" "<Project />\n")
file(WRITE "${script_project}/hobi.project.json"
    "{\"schema\":1,\"name\":\"ScriptDemo\",\"scene\":\"scene.hbnscene\","
    "\"assets\":{\"source\":\"Assets\"},"
    "\"scripts\":{\"project\":\"scripts/demo.csproj\",\"output\":\"build/scripts\","
    "\"assembly\":\"build/scripts/demo.dll\"}}\n")
run_cli(script_dry_output script build --project "${script_project}" --dry-run --json)
if(NOT script_dry_output MATCHES "\"built\":false")
    message(FATAL_ERROR "script build dry-run executed the compiler: ${script_dry_output}")
endif()
if(NOT script_dry_output MATCHES "\"assembly\":\".*demo\\.dll\"")
    message(FATAL_ERROR "script build dry-run reported the wrong assembly: ${script_dry_output}")
endif()

run_cli_fail(2 invalid_group_output nope --json)
if(NOT invalid_group_output MATCHES "\"ok\":false")
    message(FATAL_ERROR "invalid command did not return a JSON failure: ${invalid_group_output}")
endif()

run_cli_fail(3 missing_entity_output entity get --project "${project}" --id 999999 --json)
if(NOT missing_entity_output MATCHES "\"code\":\"not_found\"")
    message(FATAL_ERROR "missing entity did not return not_found: ${missing_entity_output}")
endif()

file(WRITE "${WORK_DIR}/bad_plan.jsonl"
    "{\"cmd\":\"entity.create\",\"args\":{\"name\":\"RollbackCube\"}}\n"
    "{\"cmd\":\"entity.rename\",\"args\":{\"id\":\"999999\",\"name\":\"Nope\"}}\n")
run_cli_fail(4 bad_batch_output batch "${WORK_DIR}/bad_plan.jsonl" --project "${project}" --json)
if(NOT bad_batch_output MATCHES "\"saved\":false")
    message(FATAL_ERROR "failed batch saved the scene: ${bad_batch_output}")
endif()
run_cli(after_fail_output entity list --project "${project}" --json)
if(after_fail_output MATCHES "RollbackCube")
    message(FATAL_ERROR "failed batch persisted an entity: ${after_fail_output}")
endif()
