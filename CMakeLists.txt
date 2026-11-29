cmake_minimum_required(VERSION 3.20)
project(sharing_platform LANGUAGES C CXX)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/bin)

find_package(PkgConfig REQUIRED)
find_package(Threads REQUIRED)
pkg_check_modules(SODIUM REQUIRED libsodium)

include(FetchContent)
FetchContent_Declare(
    httplib
    GIT_REPOSITORY https://github.com/yhirose/cpp-httplib.git
    GIT_TAG v0.15.3
)
FetchContent_Declare(
    nlohmann_json
    GIT_REPOSITORY https://github.com/nlohmann/json.git
    GIT_TAG v3.11.3
)
FetchContent_MakeAvailable(httplib nlohmann_json)

set(SQLITE3_DIR ${CMAKE_BINARY_DIR}/sqlite-amalgamation-3460100)
if(NOT EXISTS ${SQLITE3_DIR}/sqlite3.c)
    set(SQLITE3_ARCHIVE ${CMAKE_BINARY_DIR}/sqlite-amalgamation-3460100.zip)
    file(DOWNLOAD
        https://www.sqlite.org/2024/sqlite-amalgamation-3460100.zip
        ${SQLITE3_ARCHIVE}
        EXPECTED_HASH SHA256=77823cb110929c2bcb0f5d48e4833b5c59a8a6e40cdea3936b99e199dbbe5784
    )
    file(ARCHIVE_EXTRACT INPUT ${SQLITE3_ARCHIVE} DESTINATION ${CMAKE_BINARY_DIR})
endif()

add_library(sqlite3 STATIC ${SQLITE3_DIR}/sqlite3.c)
target_include_directories(sqlite3 PUBLIC ${SQLITE3_DIR})
target_compile_definitions(sqlite3 PRIVATE SQLITE_ENABLE_FTS5)
target_compile_options(sqlite3 PRIVATE -w)

file(GLOB_RECURSE SOURCES CONFIGURE_DEPENDS
    "src/*.cpp"
)

add_executable(sharing_platform ${SOURCES} src/db/spellfix.c)

set_source_files_properties(src/db/spellfix.c PROPERTIES COMPILE_FLAGS "-DSQLITE_CORE")

target_include_directories(sharing_platform PRIVATE
    src
    src/db
    src/domain
    src/http
    src/repositories
    src/services
    src/utils
    ${SODIUM_INCLUDE_DIRS}
    ${SQLITE3_DIR} 
)

target_link_directories(sharing_platform PRIVATE ${SODIUM_LIBRARY_DIRS})

target_link_libraries(sharing_platform PRIVATE
    sqlite3 
    ${SODIUM_LIBRARIES}
    httplib::httplib
    nlohmann_json::nlohmann_json
    Threads::Threads
)

target_compile_options(sharing_platform PRIVATE
    -Wall -Wextra
)

option(BUILD_TESTING   "Build unit tests (Catch2)" ON)
option(ENABLE_COVERAGE "Add code-coverage instrumentation (GCC / Clang)" OFF)

if(ENABLE_COVERAGE)
    if(NOT CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang|AppleClang")
        message(FATAL_ERROR
            "ENABLE_COVERAGE needs GCC or Clang, got '${CMAKE_CXX_COMPILER_ID}'")
    endif()
    message(STATUS "Coverage instrumentation: ON (compiler=${CMAKE_CXX_COMPILER_ID})")
    add_compile_options(--coverage -O0 -g)
    add_link_options(--coverage)
endif()

if(BUILD_TESTING)
    file(GLOB_RECURSE PLATFORM_SOURCES CONFIGURE_DEPENDS "src/*.cpp")
    list(FILTER PLATFORM_SOURCES EXCLUDE REGEX "/main\\.cpp$")

    add_library(platform_core STATIC ${PLATFORM_SOURCES} src/db/spellfix.c)
    set_source_files_properties(src/db/spellfix.c PROPERTIES COMPILE_FLAGS "-DSQLITE_CORE")

    target_include_directories(platform_core PUBLIC
        src
        src/db
        src/domain
        src/http
        src/repositories
        src/services
        src/utils
        ${SODIUM_INCLUDE_DIRS}
        ${SQLITE3_DIR}
    )
    target_link_directories(platform_core PUBLIC ${SODIUM_LIBRARY_DIRS})
    target_link_libraries(platform_core PUBLIC
        sqlite3
        ${SODIUM_LIBRARIES}
        httplib::httplib
        nlohmann_json::nlohmann_json
        Threads::Threads
    )
    target_compile_options(platform_core PUBLIC -Wall -Wextra)

    find_package(Catch2 3 QUIET)

    if(NOT Catch2_FOUND)
        message(STATUS "Catch2 not found system-wide; fetching v3.5.2 via FetchContent")
        FetchContent_Declare(
            Catch2
            GIT_REPOSITORY https://github.com/catchorg/Catch2.git
            GIT_TAG        v3.5.2
        )
        FetchContent_MakeAvailable(Catch2)
    else()
        message(STATUS "Catch2: using system install")
    endif()

    if(catch2_SOURCE_DIR)
        list(APPEND CMAKE_MODULE_PATH "${catch2_SOURCE_DIR}/extras")
    else()
        list(APPEND CMAKE_MODULE_PATH "${Catch2_DIR}")
    endif()
    include(CTest)
    include(Catch)
    enable_testing()

    file(GLOB_RECURSE TEST_SOURCES CONFIGURE_DEPENDS "test/*.cpp")

    foreach(_src ${TEST_SOURCES})
        get_filename_component(_name ${_src} NAME_WE)
        add_executable(${_name} ${_src})
        target_link_libraries(${_name} PRIVATE platform_core Catch2::Catch2WithMain)
        catch_discover_tests(${_name})
    endforeach()
endif() 