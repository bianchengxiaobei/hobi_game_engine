add_executable(hobi_new_game main.cpp asset_scene.cpp)
target_link_libraries(hobi_new_game PRIVATE hbn_full)
hbn_set_engine_warnings(hobi_new_game)
hbn_set_runtime_library(hobi_new_game)
set_target_properties(hobi_new_game PROPERTIES FOLDER "game")

if(HBN_HAS_ALL_SIBLING_MODULES)
    target_compile_definitions(hobi_new_game PRIVATE HBN_LINK_SIBLING_MODULES=1)
endif()

if(HBN_BUILD_TESTS)
    add_test(NAME hbn.integration.game_loop COMMAND hobi_new_game --headless --frames=3)
    set_tests_properties(hbn.integration.game_loop PROPERTIES
        LABELS integration
        TIMEOUT 15)
endif()
