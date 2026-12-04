if(NOT NAV_BAKE OR NOT ROOT)
    message(FATAL_ERROR "nav_bake_tiles requires NAV_BAKE and ROOT")
endif()

file(REMOVE_RECURSE "${ROOT}")
file(MAKE_DIRECTORY "${ROOT}")

execute_process(
    COMMAND "${NAV_BAKE}"
        --demo
        --grid-origin-x=0
        --grid-origin-z=0
        --grid-tile-width=20
        --grid-tile-height=20
        "--grid-output-dir=${ROOT}/tiles"
        "--report=${ROOT}/grid_report.json"
    RESULT_VARIABLE bake_result
    OUTPUT_VARIABLE bake_output
    ERROR_VARIABLE bake_error)
if(NOT bake_result EQUAL 0)
    message(FATAL_ERROR "split navmesh bake failed (${bake_result}): ${bake_output}${bake_error}")
endif()
if(NOT bake_output MATCHES "wrote 4 tiles")
    message(FATAL_ERROR "split navmesh bake did not report 4 tiles: ${bake_output}")
endif()

set(expected_tiles
    "tile_-1_-1.hbnnav"
    "tile_-1_0.hbnnav"
    "tile_0_-1.hbnnav"
    "tile_0_0.hbnnav")
foreach(name IN LISTS expected_tiles)
    set(path "${ROOT}/tiles/${name}")
    if(NOT EXISTS "${path}")
        message(FATAL_ERROR "split navmesh tile is missing: ${path}")
    endif()
    file(SIZE "${path}" size)
    if(size LESS 64)
        message(FATAL_ERROR "split navmesh tile is empty: ${path}")
    endif()
    file(READ "${path}" magic HEX LIMIT 8)
    if(NOT magic STREQUAL "48424e4e41563100")
        message(FATAL_ERROR "split navmesh tile has invalid magic: ${path}")
    endif()
    file(READ "${path}" version HEX OFFSET 8 LIMIT 4)
    if(NOT version STREQUAL "02000000")
        message(FATAL_ERROR "split navmesh tile is not v2: ${path}")
    endif()
endforeach()

set(report_path "${ROOT}/grid_report.json")
if(NOT EXISTS "${report_path}")
    message(FATAL_ERROR "navmesh bake report is missing: ${report_path}")
endif()
file(READ "${report_path}" report)
if(NOT report MATCHES "\"split\": true")
    message(FATAL_ERROR "navmesh bake report did not mark split output: ${report}")
endif()
if(NOT report MATCHES "\"tiles\": 4")
    message(FATAL_ERROR "navmesh bake report did not record 4 tiles: ${report}")
endif()
if(NOT report MATCHES "\"source\": \"render\"")
    message(FATAL_ERROR "navmesh bake report did not record render source: ${report}")
endif()
if(NOT report MATCHES "\"sourceHash\": \"[0-9a-f]+\"")
    message(FATAL_ERROR "navmesh bake report did not record a source hash: ${report}")
endif()

execute_process(
    COMMAND "${NAV_BAKE}"
        --demo
        --grid-tile-width=20
        "--grid-output-dir=${ROOT}/missing_height"
    RESULT_VARIABLE invalid_result
    OUTPUT_VARIABLE invalid_output
    ERROR_VARIABLE invalid_error)
if(invalid_result EQUAL 0)
    message(FATAL_ERROR "split navmesh bake accepted missing grid height")
endif()
if(NOT invalid_error MATCHES "requires --grid-tile-width and --grid-tile-height")
    message(FATAL_ERROR "split navmesh bake did not report missing grid settings: ${invalid_output}${invalid_error}")
endif()
