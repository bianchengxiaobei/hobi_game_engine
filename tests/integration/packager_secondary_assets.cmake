if(NOT PACKAGER OR NOT ROOT)
    message(FATAL_ERROR "packager_secondary_assets requires PACKAGER and ROOT")
endif()

set(root "${ROOT}")
file(REMOVE_RECURSE "${root}")
file(MAKE_DIRECTORY "${root}/assets/cloth")
file(MAKE_DIRECTORY "${root}/assets/fracture")

file(WRITE "${root}/game.exe" "fake executable")
file(WRITE "${root}/assets/manifest.bytes" "BASE")
file(WRITE "${root}/assets/asset_catalog.json"
    "{\"schema\":1,\"assets\":{\"aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa\":{\"source\":\"meshes/hero\",\"variants\":[{\"name\":\"default\",\"guid\":\"11111111111111111111111111111111\",\"address\":\"meshes/hero\"}]}},\"groups\":[],\"meshLods\":{}}\n")
file(WRITE "${root}/assets/cloth/hero.hbncloth"
    "{\"version\":1,\"sourceMesh\":\"11111111111111111111111111111111\",\"sourceHash\":\"sha256:hero\",\"pinnedVertices\":[0,2],\"skin\":[{\"bone\":\"Hips\",\"vertex\":0,\"weight\":1.0}],\"jolt\":{\"friction\":0.2,\"restitution\":0.1,\"iterations\":5},\"collision\":{\"layer\":1,\"mask\":4294967295},\"selfCollision\":false}\n")
file(WRITE "${root}/assets/fracture/cover.hbnfracture"
    "{\"version\":1,\"sourceMesh\":\"11111111111111111111111111111111\",\"sourceHash\":\"sha256:cover\",\"maxChunks\":4,\"chunks\":[{\"mesh\":\"11111111111111111111111111111111\",\"material\":\"11111111111111111111111111111111\",\"mass\":1.0,\"localTransform\":[1,0,0,0,0,1,0,0,0,0,1,0,0,0,0,1]}]}\n")

execute_process(
    COMMAND "${PACKAGER}"
        "--game=${root}/game.exe"
        "--assets=${root}/assets"
        "--output=${root}/valid"
        --package=secondary_fixture
        --force
    RESULT_VARIABLE valid_result
    OUTPUT_VARIABLE valid_output
    ERROR_VARIABLE valid_error)
if(NOT valid_result EQUAL 0)
    message(FATAL_ERROR "packager rejected a valid cloth asset: ${valid_output}${valid_error}")
endif()
if(NOT valid_output MATCHES "1 cloth assets validated")
    message(FATAL_ERROR "packager did not report cloth validation: ${valid_output}")
endif()
if(NOT EXISTS "${root}/valid/assets/cloth/hero.hbncloth")
    message(FATAL_ERROR "packaged cloth asset is missing from the output")
endif()

file(WRITE "${root}/assets/cloth/missing_mesh.hbncloth"
    "{\"version\":1,\"sourceMesh\":\"22222222222222222222222222222222\",\"sourceHash\":\"sha256:missing\"}\n")
execute_process(
    COMMAND "${PACKAGER}"
        "--game=${root}/game.exe"
        "--assets=${root}/assets"
        "--output=${root}/invalid_missing"
        --package=secondary_fixture
        --force
    RESULT_VARIABLE missing_result
    OUTPUT_VARIABLE missing_output
    ERROR_VARIABLE missing_error)
if(missing_result EQUAL 0)
    message(FATAL_ERROR "packager accepted a cloth asset with a missing source mesh")
endif()
if(NOT missing_error MATCHES "sourceMesh is missing from asset_catalog.json")
    message(FATAL_ERROR "packager did not report the missing cloth source mesh: ${missing_output}${missing_error}")
endif()

file(REMOVE "${root}/assets/cloth/missing_mesh.hbncloth")
if(NOT valid_output MATCHES "1 fracture assets validated")
    message(FATAL_ERROR "packager did not report fracture validation: ${valid_output}")
endif()
if(NOT EXISTS "${root}/valid/assets/fracture/cover.hbnfracture")
    message(FATAL_ERROR "packaged fracture asset is missing from the output")
endif()

file(WRITE "${root}/assets/fracture/missing_mesh.hbnfracture"
    "{\"version\":1,\"sourceMesh\":\"22222222222222222222222222222222\",\"sourceHash\":\"sha256:missing\",\"chunks\":[{\"mesh\":\"11111111111111111111111111111111\"}]}\n")
execute_process(
    COMMAND "${PACKAGER}"
        "--game=${root}/game.exe"
        "--assets=${root}/assets"
        "--output=${root}/invalid_fracture_missing"
        --package=secondary_fixture
        --force
    RESULT_VARIABLE fracture_missing_result
    OUTPUT_VARIABLE fracture_missing_output
    ERROR_VARIABLE fracture_missing_error)
if(fracture_missing_result EQUAL 0)
    message(FATAL_ERROR "packager accepted a fracture asset with a missing source mesh")
endif()
if(NOT fracture_missing_error MATCHES "sourceMesh is missing from asset_catalog.json")
    message(FATAL_ERROR "packager did not report the missing fracture source mesh: ${fracture_missing_output}${fracture_missing_error}")
endif()

file(REMOVE "${root}/assets/fracture/missing_mesh.hbnfracture")
file(WRITE "${root}/assets/fracture/bad_hash.hbnfracture"
    "{\"version\":1,\"sourceMesh\":\"11111111111111111111111111111111\",\"sourceHash\":\"\",\"chunks\":[{\"mesh\":\"11111111111111111111111111111111\"}]}\n")
execute_process(
    COMMAND "${PACKAGER}"
        "--game=${root}/game.exe"
        "--assets=${root}/assets"
        "--output=${root}/invalid_fracture_hash"
        --package=secondary_fixture
        --force
    RESULT_VARIABLE fracture_hash_result
    OUTPUT_VARIABLE fracture_hash_output
    ERROR_VARIABLE fracture_hash_error)
if(fracture_hash_result EQUAL 0)
    message(FATAL_ERROR "packager accepted a fracture asset with an empty source hash")
endif()
if(NOT fracture_hash_error MATCHES "sourceHash must be a non-empty string")
    message(FATAL_ERROR "packager did not report the bad fracture hash: ${fracture_hash_output}${fracture_hash_error}")
endif()

file(REMOVE "${root}/assets/fracture/bad_hash.hbnfracture")
file(WRITE "${root}/assets/fracture/bad_chunk.hbnfracture"
    "{\"version\":1,\"sourceMesh\":\"11111111111111111111111111111111\",\"sourceHash\":\"sha256:bad\",\"chunks\":[{\"positions\":[0,0,0,1,0,0,0,1,0],\"indices\":[0,1,9]}]}\n")
execute_process(
    COMMAND "${PACKAGER}"
        "--game=${root}/game.exe"
        "--assets=${root}/assets"
        "--output=${root}/invalid_fracture_chunk"
        --package=secondary_fixture
        --force
    RESULT_VARIABLE fracture_chunk_result
    OUTPUT_VARIABLE fracture_chunk_output
    ERROR_VARIABLE fracture_chunk_error)
if(fracture_chunk_result EQUAL 0)
    message(FATAL_ERROR "packager accepted a fracture chunk with a bad index")
endif()
if(NOT fracture_chunk_error MATCHES "out-of-range index")
    message(FATAL_ERROR "packager did not report the bad fracture index: ${fracture_chunk_output}${fracture_chunk_error}")
endif()
file(REMOVE "${root}/assets/fracture/bad_chunk.hbnfracture")
file(WRITE "${root}/assets/cloth/bad_hash.hbncloth"
    "{\"version\":1,\"sourceMesh\":\"11111111111111111111111111111111\",\"sourceHash\":\"\"}\n")
execute_process(
    COMMAND "${PACKAGER}"
        "--game=${root}/game.exe"
        "--assets=${root}/assets"
        "--output=${root}/invalid_hash"
        --package=secondary_fixture
        --force
    RESULT_VARIABLE hash_result
    OUTPUT_VARIABLE hash_output
    ERROR_VARIABLE hash_error)
if(hash_result EQUAL 0)
    message(FATAL_ERROR "packager accepted a cloth asset with an empty source hash")
endif()
if(NOT hash_error MATCHES "sourceHash must be a non-empty string")
    message(FATAL_ERROR "packager did not report the bad cloth hash: ${hash_output}${hash_error}")
endif()

file(REMOVE "${root}/assets/cloth/bad_hash.hbncloth")
file(WRITE "${root}/assets/cloth/bad_vertex.hbncloth"
    "{\"version\":1,\"sourceMesh\":\"11111111111111111111111111111111\",\"sourceHash\":\"sha256:hero\",\"skin\":[{\"bone\":\"Hips\",\"vertex\":-1,\"weight\":1.0}]}\n")
execute_process(
    COMMAND "${PACKAGER}"
        "--game=${root}/game.exe"
        "--assets=${root}/assets"
        "--output=${root}/invalid_vertex"
        --package=secondary_fixture
        --force
    RESULT_VARIABLE vertex_result
    OUTPUT_VARIABLE vertex_output
    ERROR_VARIABLE vertex_error)
if(vertex_result EQUAL 0)
    message(FATAL_ERROR "packager accepted a negative cloth skin vertex")
endif()
if(NOT vertex_error MATCHES "skin vertex must be a valid uint32")
    message(FATAL_ERROR "packager did not report the bad cloth vertex: ${vertex_output}${vertex_error}")
endif()
