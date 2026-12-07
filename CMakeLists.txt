cmake_minimum_required(VERSION 3.20)
project(UFC_Championship LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# Static MSVC runtime so the .exe runs on other Windows PCs without the VC++ redistributable.
if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
    set(CMAKE_BUILD_TYPE Release CACHE STRING "Build type" FORCE)   # single-config generators (Linux)
endif()

option(UFC_BUILD_PYTHON "Build the Python SDK" OFF)
option(UFC_BUILD_TESTS "Build native tests" ON)
option(UFC_BUILD_TOOLS "Build headless tools" ON)
if(DEFINED SKBUILD)
    set(UFC_BUILD_GAME OFF CACHE BOOL "" FORCE)
    set(UFC_BUILD_TESTS OFF CACHE BOOL "" FORCE)
    set(UFC_BUILD_TOOLS OFF CACHE BOOL "" FORCE)
    set(UFC_BUILD_PYTHON ON CACHE BOOL "" FORCE)
endif()

if(MSVC)
    set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
    if(UFC_BUILD_PYTHON)
        set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>DLL")
    endif()
    add_compile_options(/utf-8 /W3)
endif()

option(UFC_BUILD_GAME "Build the raylib game executable (needs network on first configure)" ON)

# ---------------------------------------------------------------- raylib
if(UFC_BUILD_GAME)
include(FetchContent)
# Offline builds: the Linux source package ships raylib in third_party/raylib.
if(EXISTS "${CMAKE_SOURCE_DIR}/third_party/raylib/CMakeLists.txt")
    set(FETCHCONTENT_SOURCE_DIR_RAYLIB "${CMAKE_SOURCE_DIR}/third_party/raylib" CACHE PATH "" FORCE)
endif()
set(BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)
set(BUILD_GAMES OFF CACHE BOOL "" FORCE)
FetchContent_Declare(
    raylib
    URL https://github.com/raysan5/raylib/archive/refs/tags/5.5.tar.gz
    DOWNLOAD_EXTRACT_TIMESTAMP TRUE
)
FetchContent_MakeAvailable(raylib)
endif()

# ---------------------------------------------------------------- core (game logic, no window code)
file(GLOB CORE_SOURCES CONFIGURE_DEPENDS
    src/AttackData.cpp
    src/Fighter.cpp
    src/FighterFactory.cpp
    src/CustomFighter.cpp
    src/CombatSystem.cpp
    src/DamageSystem.cpp
    src/ComboSystem.cpp
    src/AIController.cpp
    src/Match.cpp
    src/MatchAdvanced.cpp
    src/AdvancedAI.cpp
    src/Commentary.cpp
    src/AnimationController.cpp
    src/FigureArt.cpp
    src/SoftwareCanvas.cpp
    src/SceneRenderer.cpp
    src/RoundManager.cpp
    src/FightStatistics.cpp
    src/SimpleControls.cpp
    src/Championship.cpp
    src/PlayerProfile.cpp
    src/OpponentModel.cpp
    src/Tournament.cpp
    src/ReplayTrace.cpp
    src/NativeController.cpp
    src/FightEnv.cpp
    src/CornerAdvisor.cpp
    src/MiniJson.cpp
    src/LiveServer.cpp
    src/fighters/*.cpp
)
add_library(ufc_core STATIC ${CORE_SOURCES})
# Results must not depend on whether the compiler fuses a*b+c into one instruction (FMA). x86-64 builds
# without -mfma never fuse; arm64 compilers do by default, which made x86-64 traces fail on Apple Silicon
# in 2.3.0. MSVC does not contract by default.
if(CMAKE_CXX_COMPILER_ID MATCHES "Clang|GNU")
    target_compile_options(ufc_core PUBLIC -ffp-contract=off)
endif()
target_include_directories(ufc_core PUBLIC include src/fighters)
set_target_properties(ufc_core PROPERTIES POSITION_INDEPENDENT_CODE ON)
if(WIN32)
    target_link_libraries(ufc_core PUBLIC ws2_32)   # local live-simulation server (loopback TCP)
endif()
find_package(Git QUIET)
set(UFC_GIT_DESCRIBE "unknown")
if(DEFINED ENV{UFC_GIT_DESCRIBE} AND NOT "$ENV{UFC_GIT_DESCRIBE}" STREQUAL "")
    # release builds from the sdist (no .git) pass the commit explicitly
    set(UFC_GIT_DESCRIBE "$ENV{UFC_GIT_DESCRIBE}")
elseif(GIT_FOUND)
    execute_process(COMMAND "${GIT_EXECUTABLE}" describe --always --dirty
        WORKING_DIRECTORY "${CMAKE_SOURCE_DIR}" OUTPUT_VARIABLE GIT_DESCRIPTION
        OUTPUT_STRIP_TRAILING_WHITESPACE ERROR_QUIET RESULT_VARIABLE GIT_STATUS)
    if(GIT_STATUS EQUAL 0)
        set(UFC_GIT_DESCRIBE "${GIT_DESCRIPTION}")
    endif()
endif()
target_compile_definitions(ufc_core PUBLIC UFC_GIT_DESCRIBE="${UFC_GIT_DESCRIBE}")
if(UFC_BUILD_PYTHON)
    find_package(Python REQUIRED COMPONENTS Interpreter Development.Module)
    find_package(pybind11 CONFIG REQUIRED)
    pybind11_add_module(_core python/src/bindings.cpp)
    target_link_libraries(_core PRIVATE ufc_core)
    install(TARGETS _core LIBRARY DESTINATION ufc_env RUNTIME DESTINATION ufc_env)
endif()

# ---------------------------------------------------------------- game executable
if(UFC_BUILD_GAME)
file(GLOB APP_SOURCES CONFIGURE_DEPENDS
    main.cpp
    src/Game.cpp
    src/ScreenManager.cpp
    src/InputManager.cpp
    src/ResourceManager.cpp
    src/AudioManager.cpp
    src/RaylibCanvas.cpp
    src/FighterRenderer.cpp
    src/SceneArt.cpp
    src/UI.cpp
    src/screens/*.cpp
)
if(WIN32)
    list(APPEND APP_SOURCES resources/app.rc)   # exe icon for Explorer / taskbar
endif()
add_executable(UFC_Championship ${APP_SOURCES})
target_include_directories(UFC_Championship PRIVATE include src/screens)
target_link_libraries(UFC_Championship PRIVATE ufc_core raylib)
if(MSVC)
    # Windows GUI app (no console) in Release; keep console in Debug for logs.
    set_target_properties(UFC_Championship PROPERTIES
        LINK_FLAGS_RELEASE "/SUBSYSTEM:WINDOWS /ENTRY:wmainCRTStartup")
endif()
if(UNIX AND NOT APPLE)
    # Portable Linux binary: bundle the C++ runtime; X11/GL/ALSA come from the system.
    target_link_options(UFC_Championship PRIVATE -static-libstdc++ -static-libgcc)
endif()

# Copy assets next to the executable after each build.
add_custom_command(TARGET UFC_Championship POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_directory
            ${CMAKE_SOURCE_DIR}/assets $<TARGET_FILE_DIR:UFC_Championship>/assets)
# Release builds are also copied to the project root, next to assets/, so the game can be
# started by double-clicking UFC_Championship(.exe) in the repository folder.
add_custom_command(TARGET UFC_Championship POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E $<IF:$<CONFIG:Release>,copy_if_different,true>
            $<TARGET_FILE:UFC_Championship> ${CMAKE_SOURCE_DIR}/$<TARGET_FILE_NAME:UFC_Championship>)
endif()

# ---------------------------------------------------------------- headless logic tests
if(UFC_BUILD_TESTS)
add_executable(logic_tests tests/logic_tests.cpp)
target_link_libraries(logic_tests PRIVATE ufc_core)
# fixtures under tests/data are found from any working directory
target_compile_definitions(logic_tests PRIVATE UFC_SOURCE_DIR="${CMAKE_SOURCE_DIR}")

enable_testing()
add_test(NAME logic_tests COMMAND logic_tests)
add_executable(advanced_tests tests/advanced_tests.cpp)
target_link_libraries(advanced_tests PRIVATE ufc_core)
add_test(NAME advanced_tests COMMAND advanced_tests)
endif()

if(UFC_BUILD_TOOLS)
add_executable(balance_sim tools/balance_sim.cpp)
target_link_libraries(balance_sim PRIVATE ufc_core)

add_executable(fight_env_demo tools/fight_env_demo.cpp)
target_link_libraries(fight_env_demo PRIVATE ufc_core)

# direct C++ verification of a trace (no Python): used by the cross-interface consistency checks
add_executable(trace_verify tools/trace_verify.cpp)
target_link_libraries(trace_verify PRIVATE ufc_core)

# native-AI balance experiment, Legacy and Advanced rulesets separately
add_executable(advanced_balance tools/advanced_balance.cpp)
target_link_libraries(advanced_balance PRIVATE ufc_core)
endif()
