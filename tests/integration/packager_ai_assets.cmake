if(NOT PACKAGER OR NOT NAV_BAKE OR NOT GAME OR NOT ROOT)
    message(FATAL_ERROR "packager_ai_assets requires PACKAGER, NAV_BAKE, GAME, and ROOT")
endif()

file(REMOVE_RECURSE "${ROOT}")
file(MAKE_DIRECTORY "${ROOT}/assets")

execute_process(
    COMMAND "${NAV_BAKE}" --demo "--output=${ROOT}/assets/demo.hbnnav"
    RESULT_VARIABLE bake_result
    OUTPUT_VARIABLE bake_output
    ERROR_VARIABLE bake_error)
if(NOT bake_result EQUAL 0 OR NOT EXISTS "${ROOT}/assets/demo.hbnnav")
    message(FATAL_ERROR "navmesh bake failed (${bake_result}): ${bake_output}${bake_error}")
endif()

file(WRITE "${ROOT}/assets/test.hbnbt"
    "<root BTCPP_format=\"4\"><BehaviorTree ID=\"T\"><Wait seconds=\"0.1\"/></BehaviorTree></root>\n")

execute_process(
    COMMAND "${PACKAGER}"
        "--game=${GAME}"
        "--assets=${ROOT}/assets"
        "--output=${ROOT}/valid"
        --package=ai_fixture
        --force
    RESULT_VARIABLE package_result
    OUTPUT_VARIABLE package_output
    ERROR_VARIABLE package_error)
if(NOT package_result EQUAL 0)
    message(FATAL_ERROR "packager rejected valid AI assets: ${package_output}${package_error}")
endif()
if(NOT package_output MATCHES "1 navmesh, 1 behavior trees validated")
    message(FATAL_ERROR "packager did not validate AI assets: ${package_output}")
endif()
if(NOT EXISTS "${ROOT}/valid/assets/demo.hbnnav" OR
   NOT EXISTS "${ROOT}/valid/assets/test.hbnbt")
    message(FATAL_ERROR "packaged AI assets are missing from the output")
endif()

file(WRITE "${ROOT}/assets/bad.hbnnav" "bad")
execute_process(
    COMMAND "${PACKAGER}"
        "--game=${GAME}"
        "--assets=${ROOT}/assets"
        "--output=${ROOT}/invalid"
        --package=ai_fixture
        --force
    RESULT_VARIABLE invalid_result
    OUTPUT_VARIABLE invalid_output
    ERROR_VARIABLE invalid_error)
if(invalid_result EQUAL 0)
    message(FATAL_ERROR "packager accepted an invalid navmesh asset")
endif()
if(NOT invalid_error MATCHES "navmesh asset is too small")
    message(FATAL_ERROR "packager did not report the invalid navmesh: ${invalid_output}${invalid_error}")
endif()

file(REMOVE "${ROOT}/assets/bad.hbnnav")
file(WRITE "${ROOT}/assets/bad.hbnbt" "not a tree")
execute_process(
    COMMAND "${PACKAGER}"
        "--game=${GAME}"
        "--assets=${ROOT}/assets"
        "--output=${ROOT}/invalid_tree"
        --package=ai_fixture
        --force
    RESULT_VARIABLE invalid_tree_result
    OUTPUT_VARIABLE invalid_tree_output
    ERROR_VARIABLE invalid_tree_error)
if(invalid_tree_result EQUAL 0)
    message(FATAL_ERROR "packager accepted an invalid behavior tree asset")
endif()
if(NOT invalid_tree_error MATCHES "behavior tree asset is not XML or JSON")
    message(FATAL_ERROR "packager did not report the invalid tree: ${invalid_tree_output}${invalid_tree_error}")
endif()
