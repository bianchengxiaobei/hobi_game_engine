if(NOT PACKAGER OR NOT ROOT)
    message(FATAL_ERROR "packager_scene requires PACKAGER and ROOT")
endif()

set(root "${ROOT}")
file(REMOVE_RECURSE "${root}")
file(MAKE_DIRECTORY "${root}/assets")

file(WRITE "${root}/game.exe" "fake executable")
file(WRITE "${root}/assets/manifest.bytes" "BASE")
file(WRITE "${root}/assets/asset_catalog.json" "{\"schema\":1,\"assets\":{},\"groups\":[],\"meshLods\":{}}\n")
file(WRITE "${root}/main.hbnscene" "{\"schema\":1}\n")

execute_process(
    COMMAND "${PACKAGER}"
        "--game=${root}/game.exe"
        "--assets=${root}/assets"
        "--output=${root}/output"
        --package=scene_fixture
        --package-version=1.2.3
        "--scene=${root}/main.hbnscene"
        "--report-json=${root}/report.json"
        --force
    RESULT_VARIABLE result
    OUTPUT_VARIABLE output
    ERROR_VARIABLE error)
if(NOT result EQUAL 0)
    message(FATAL_ERROR "packager rejected the scene fixture: ${output}${error}")
endif()

foreach(path IN ITEMS
        "output/package.json"
        "output/run.bat"
        "output/assets/asset_catalog.json"
        "output/scenes/main.hbnscene"
        "report.json")
    if(NOT EXISTS "${root}/${path}")
        message(FATAL_ERROR "packager did not create ${path}")
    endif()
endforeach()

file(READ "${root}/output/package.json" package_json)
if(NOT package_json MATCHES "\"scene\": \"scenes/main.hbnscene\"")
    message(FATAL_ERROR "package.json is missing the scene field: ${package_json}")
endif()

file(READ "${root}/output/run.bat" run_bat)
string(FIND "${run_bat}" "--scene=%~dp0scenes\\main.hbnscene" scene_position)
if(scene_position EQUAL -1)
    message(FATAL_ERROR "run.bat is missing the scene argument: ${run_bat}")
endif()

file(READ "${root}/report.json" report)
if(NOT report MATCHES "\"scene\": \"scenes/main.hbnscene\"")
    message(FATAL_ERROR "report is missing the scene field: ${report}")
endif()
if(NOT report MATCHES "\"exitCode\": 0")
    message(FATAL_ERROR "report does not record a successful exit code: ${report}")
endif()
if(NOT report MATCHES "\"scenes/main.hbnscene\"")
    message(FATAL_ERROR "report does not list the copied scene: ${report}")
endif()

execute_process(
    COMMAND "${PACKAGER}"
        "--game=${root}/game.exe"
        "--assets=${root}/assets"
        "--output=${root}/missing-output"
        --package=scene_fixture
        "--scene=${root}/missing.hbnscene"
        "--report-json=${root}/failure.json"
        --force
    RESULT_VARIABLE failure_result
    OUTPUT_VARIABLE failure_output
    ERROR_VARIABLE failure_error)
if(failure_result EQUAL 0)
    message(FATAL_ERROR "packager accepted a missing scene: ${failure_output}")
endif()
if(NOT EXISTS "${root}/failure.json")
    message(FATAL_ERROR "packager did not write a failure report")
endif()
file(READ "${root}/failure.json" failure_report)
if(NOT failure_report MATCHES "\"exitCode\": 1")
    message(FATAL_ERROR "failure report does not record exit code 1: ${failure_report}")
endif()
if(NOT failure_report MATCHES "scene file does not exist")
    message(FATAL_ERROR "failure report does not include the scene error: ${failure_report}")
endif()
