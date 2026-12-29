cmake_minimum_required(VERSION 3.16)

project(OpenGLProjectCore LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
    set(CMAKE_BUILD_TYPE Release CACHE STRING "Build type" FORCE)
endif()

find_package(OpenGL REQUIRED)
if(NOT APPLE)
    if(WIN32)
        set(GLEW_USE_STATIC_LIBS TRUE)
        add_compile_definitions(NOMINMAX WIN32_LEAN_AND_MEAN)
    endif()
    find_package(GLEW REQUIRED)
endif()
find_package(glfw3 REQUIRED)
find_package(glm CONFIG QUIET)
find_package(Threads REQUIRED)

if(NOT TARGET glm::glm)
    find_path(GLM_INCLUDE_DIR glm/glm.hpp REQUIRED)
    add_library(glm::glm INTERFACE IMPORTED)
    set_target_properties(glm::glm PROPERTIES
        INTERFACE_INCLUDE_DIRECTORIES "${GLM_INCLUDE_DIR}")
endif()

add_library(imgui STATIC
    third_party/imgui/imgui.cpp
    third_party/imgui/imgui_draw.cpp
    third_party/imgui/imgui_impl_glfw.cpp
    third_party/imgui/imgui_impl_opengl3.cpp
    third_party/imgui/imgui_tables.cpp
    third_party/imgui/imgui_widgets.cpp
)
target_include_directories(imgui PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/third_party/imgui)
target_link_libraries(imgui PUBLIC glfw OpenGL::GL)

add_library(game_core STATIC
    App.cpp
    Assets.cpp
    Camera.cpp
    CarPhysics.cpp
    GameState.cpp
    Graphics.cpp
    Mesh.cpp
    Model3D.cpp
    PitStop.cpp
    RaceControl.cpp
    Race.cpp
    RaceAudio.cpp
    Performance.cpp
    Rendering.cpp
    Replay.cpp
    Session.cpp
    Shader.cpp
    stb_image.cpp
    TeamRadio.cpp
    tiny_obj_loader.cpp
    Track.cpp
    UI.cpp
    Window.cpp
)
target_include_directories(game_core PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(game_core
    PUBLIC
        imgui
        glfw
        OpenGL::GL
        glm::glm
        Threads::Threads
        ${CMAKE_DL_LIBS}
)

if(NOT APPLE)
    target_link_libraries(game_core PUBLIC GLEW::GLEW)
endif()

if(APPLE)
    add_executable(opengl_app MACOSX_BUNDLE main.cpp)
    set_target_properties(opengl_app PROPERTIES OUTPUT_NAME "F1 Simulator"
        MACOSX_BUNDLE_GUI_IDENTIFIER "com.f1simulator.game"
        MACOSX_BUNDLE_BUNDLE_NAME "F1 Simulator")
else()
    add_executable(opengl_app main.cpp)
endif()
target_link_libraries(opengl_app PRIVATE game_core)

include(CTest)
if(BUILD_TESTING)
    add_executable(game_tests tests/test_core.cpp)
    target_link_libraries(game_tests PRIVATE game_core)
    add_test(NAME game_tests COMMAND game_tests)
    add_executable(race_control_tests tests/test_race_control.cpp)
    target_link_libraries(race_control_tests PRIVATE game_core)
    add_test(NAME race_control_tests COMMAND race_control_tests)
    add_executable(ai_strategy_tests tests/test_ai_strategy.cpp)
    target_link_libraries(ai_strategy_tests PRIVATE game_core)
    add_test(NAME ai_strategy_tests COMMAND ai_strategy_tests)
    add_executable(damage_tests tests/test_damage.cpp)
    target_link_libraries(damage_tests PRIVATE game_core)
    add_test(NAME damage_tests COMMAND damage_tests)
    add_executable(powertrain_tests tests/test_powertrain.cpp)
    target_link_libraries(powertrain_tests PRIVATE game_core)
    add_test(NAME powertrain_tests COMMAND powertrain_tests)
    add_executable(setup_tests tests/test_setup.cpp)
    target_link_libraries(setup_tests PRIVATE game_core)
    add_test(NAME setup_tests COMMAND setup_tests)
    add_executable(replay_tests tests/test_replay.cpp)
    target_link_libraries(replay_tests PRIVATE game_core)
    add_test(NAME replay_tests COMMAND replay_tests)
    set_tests_properties(replay_tests PROPERTIES WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}")
    add_executable(race_experience_tests tests/test_race_experience.cpp)
    target_link_libraries(race_experience_tests PRIVATE game_core)
    add_test(NAME race_experience_tests COMMAND race_experience_tests)
    add_test(NAME silverstone_race COMMAND race_experience_tests "Silverstone Circuit")
    add_test(NAME monaco_race COMMAND race_experience_tests "Circuit de Monaco")
    set_tests_properties(monaco_race silverstone_race damage_tests ai_strategy_tests race_control_tests race_experience_tests PROPERTIES WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}")
endif()

# Keep the release executable and its runtime assets together after extraction.
install(TARGETS opengl_app RUNTIME DESTINATION . BUNDLE DESTINATION .)
if(APPLE)
    set(asset_directory "F1 Simulator.app/Contents/Resources")
else()
    set(asset_directory ".")
endif()
install(DIRECTORY models shaders DESTINATION "${asset_directory}"
        PATTERN "polyhaven_downloads" EXCLUDE
        PATTERN "teapot" EXCLUDE
        PATTERN "pine_forest.obj" EXCLUDE
        PATTERN "pine_forest.mtl" EXCLUDE
        PATTERN "*.blend*" EXCLUDE)
install(FILES tracks/circuits.json tracks/LICENSE.txt DESTINATION "${asset_directory}/tracks")
if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
    set_target_properties(opengl_app PROPERTIES INSTALL_RPATH "$ORIGIN/lib")
    install(FILES "$<TARGET_FILE:glfw>" DESTINATION lib RENAME "$<TARGET_SONAME_FILE_NAME:glfw>")
    install(CODE "get_filename_component(glew_library \"$<TARGET_FILE:GLEW::GLEW>\" REALPATH)
        file(INSTALL DESTINATION \"\${CMAKE_INSTALL_PREFIX}/lib\" TYPE FILE
             RENAME \"libGLEW.so.${GLEW_VERSION_MAJOR}.${GLEW_VERSION_MINOR}\" FILES \"\${glew_library}\")")
endif()
