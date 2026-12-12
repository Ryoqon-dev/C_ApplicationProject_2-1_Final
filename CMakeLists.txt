cmake_minimum_required(VERSION 3.24)
project(RegionalSafety LANGUAGES C)

if(NOT WIN32)
    message(FATAL_ERROR "This project uses Windows Winsock and CNG.")
endif()

set(CMAKE_C_STANDARD 99)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_C_EXTENSIONS OFF)
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")

include(FetchContent)
FetchContent_Declare(sqlite
    URL https://sqlite.org/2026/sqlite-amalgamation-3530400.zip
    URL_HASH SHA256=1e71ddf93849c6a6ecf58b827c0692073d2dd7ee40196158068f7b29f422e87d
    TLS_VERIFY ON
    DOWNLOAD_EXTRACT_TIMESTAMP FALSE
)
FetchContent_MakeAvailable(sqlite)
add_library(sqlite3 STATIC "${sqlite_SOURCE_DIR}/sqlite3.c")
target_include_directories(sqlite3 SYSTEM PUBLIC "${sqlite_SOURCE_DIR}")
target_compile_definitions(sqlite3 PRIVATE SQLITE_OMIT_LOAD_EXTENSION SQLITE_THREADSAFE=1)

add_executable(Server Server.c Accounts.c DataFile.c)
target_link_libraries(Server PRIVATE sqlite3 ws2_32 bcrypt)
add_executable(Client Client.c)
target_link_libraries(Client PRIVATE ws2_32)

foreach(target IN ITEMS Server Client)
    if(MSVC)
        target_compile_options(${target} PRIVATE /utf-8 /W4)
    else()
        target_compile_options(${target} PRIVATE -Wall -Wextra -finput-charset=UTF-8 -fexec-charset=UTF-8)
    endif()
endforeach()

include(CTest)
if(BUILD_TESTING)
    find_package(Python3 COMPONENTS Interpreter)
    if(Python3_Interpreter_FOUND)
        add_test(NAME integration COMMAND "${Python3_EXECUTABLE}"
            "${CMAKE_CURRENT_SOURCE_DIR}/tests/integration.py"
            "$<TARGET_FILE:Server>" "$<TARGET_FILE:Client>" "${CMAKE_CURRENT_SOURCE_DIR}/data")
        set_tests_properties(integration PROPERTIES TIMEOUT 60)
    endif()
endif()
