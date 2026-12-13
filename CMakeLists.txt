cmake_minimum_required(VERSION 3.21)

project(SimpleMentalMath VERSION 1.0.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

find_package(SDL3 CONFIG REQUIRED)
find_package(imgui CONFIG REQUIRED)
find_package(unofficial-sqlite3 CONFIG REQUIRED)

add_library(smm_core STATIC
    SimpleMentalMath/Training.cpp
    SimpleMentalMath/Training.h
    SimpleMentalMath/Database.cpp
    SimpleMentalMath/Database.h
)
target_include_directories(smm_core PUBLIC SimpleMentalMath)
target_link_libraries(smm_core PUBLIC unofficial::sqlite3::sqlite3)

if(WIN32)
    add_executable(SimpleMentalMath WIN32
        SimpleMentalMath/main.cpp
        SimpleMentalMath/App.cpp
        SimpleMentalMath/App.h
    )
else()
    add_executable(SimpleMentalMath
        SimpleMentalMath/main.cpp
        SimpleMentalMath/App.cpp
        SimpleMentalMath/App.h
    )
endif()

target_link_libraries(SimpleMentalMath PRIVATE
    smm_core
    SDL3::SDL3
    imgui::imgui
)
if(TARGET SDL3::SDL3main)
    target_link_libraries(SimpleMentalMath PRIVATE SDL3::SDL3main)
endif()

if(MSVC)
    target_compile_options(smm_core PRIVATE /W4 /permissive- /utf-8)
    target_compile_options(SimpleMentalMath PRIVATE /W4 /permissive- /utf-8)
else()
    target_compile_options(smm_core PRIVATE -Wall -Wextra -Wpedantic)
    target_compile_options(SimpleMentalMath PRIVATE -Wall -Wextra -Wpedantic)
endif()

include(CTest)
if(BUILD_TESTING)
    add_executable(smm_core_tests tests/core_tests.cpp)
    target_link_libraries(smm_core_tests PRIVATE smm_core)
    if(MSVC)
        target_compile_options(smm_core_tests PRIVATE /W4 /permissive- /utf-8)
    else()
        target_compile_options(smm_core_tests PRIVATE -Wall -Wextra -Wpedantic)
    endif()
    add_test(NAME smm_core_tests COMMAND smm_core_tests)
endif()
