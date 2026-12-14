cmake_minimum_required(VERSION 3.21)

project(SimpleMath VERSION 1.0.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

find_package(SDL3 CONFIG REQUIRED)
find_package(imgui CONFIG REQUIRED)
find_package(unofficial-sqlite3 CONFIG REQUIRED)

add_library(simplemath_core STATIC
    SimpleMath/Training.cpp
    SimpleMath/Training.h
    SimpleMath/Topics.cpp
    SimpleMath/Topics.h
    SimpleMath/Honors.cpp
    SimpleMath/Honors.h
    SimpleMath/Database.cpp
    SimpleMath/Database.h
    SimpleMath/Strings.cpp
    SimpleMath/Strings.h
    SimpleMath/Strings.def
)
target_include_directories(simplemath_core PUBLIC SimpleMath)
target_link_libraries(simplemath_core PUBLIC unofficial::sqlite3::sqlite3)

# Design tokens and text effects are shared by the application and the UI tests.
add_library(simplemath_ui STATIC
    SimpleMath/Theme.cpp
    SimpleMath/Theme.h
    SimpleMath/Effects.cpp
    SimpleMath/Effects.h
)
target_include_directories(simplemath_ui PUBLIC SimpleMath)
target_link_libraries(simplemath_ui PUBLIC imgui::imgui)
if(MSVC)
    target_compile_options(simplemath_ui PRIVATE /W4 /permissive- /utf-8)
else()
    target_compile_options(simplemath_ui PRIVATE -Wall -Wextra -Wpedantic)
endif()

set(SIMPLEMATH_APP_SOURCES
    SimpleMath/App.cpp
    SimpleMath/App.h
)

if(WIN32)
    add_executable(SimpleMath WIN32
        SimpleMath/main.cpp
        ${SIMPLEMATH_APP_SOURCES}
    )
else()
    add_executable(SimpleMath
        SimpleMath/main.cpp
        ${SIMPLEMATH_APP_SOURCES}
    )
endif()

target_link_libraries(SimpleMath PRIVATE
    simplemath_core
    simplemath_ui
    SDL3::SDL3
    imgui::imgui
)
if(TARGET SDL3::SDL3main)
    target_link_libraries(SimpleMath PRIVATE SDL3::SDL3main)
endif()

if(MSVC)
    target_compile_options(simplemath_core PRIVATE /W4 /permissive- /utf-8)
    target_compile_options(SimpleMath PRIVATE /W4 /permissive- /utf-8)
else()
    target_compile_options(simplemath_core PRIVATE -Wall -Wextra -Wpedantic)
    target_compile_options(SimpleMath PRIVATE -Wall -Wextra -Wpedantic)
endif()

include(CTest)
if(BUILD_TESTING)
    add_executable(simplemath_core_tests tests/core_tests.cpp)
    target_compile_definitions(simplemath_core_tests PRIVATE SMM_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}/SimpleMath")
    target_link_libraries(simplemath_core_tests PRIVATE simplemath_core)
    if(MSVC)
        target_compile_options(simplemath_core_tests PRIVATE /W4 /permissive- /utf-8)
    else()
        target_compile_options(simplemath_core_tests PRIVATE -Wall -Wextra -Wpedantic)
    endif()
    add_test(NAME simplemath_core_tests COMMAND simplemath_core_tests)

    add_executable(simplemath_ui_tests
        tests/ui_tests.cpp
        ${SIMPLEMATH_APP_SOURCES}
    )
    target_compile_definitions(simplemath_ui_tests PRIVATE SMM_UI_TEST)
    target_link_libraries(simplemath_ui_tests PRIVATE simplemath_core simplemath_ui SDL3::SDL3 imgui::imgui)
    if(TARGET SDL3::SDL3main)
        target_link_libraries(simplemath_ui_tests PRIVATE SDL3::SDL3main)
    endif()
    if(MSVC)
        target_compile_options(simplemath_ui_tests PRIVATE /W4 /permissive- /utf-8)
    else()
        target_compile_options(simplemath_ui_tests PRIVATE -Wall -Wextra -Wpedantic)
    endif()
    add_test(NAME simplemath_ui_tests COMMAND simplemath_ui_tests)
endif()
