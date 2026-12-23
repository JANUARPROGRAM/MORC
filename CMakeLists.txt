cmake_minimum_required(VERSION 3.16)
project(MORC VERSION 0.7.1 LANGUAGES C)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_C_EXTENSIONS OFF)

# SQLite (domain publik) dikompilasi dengan opsi minimal: tanpa thread, tanpa dlopen, tanpa file temp.
option(MORC_NO_SQLITE "bangun tanpa database" OFF)
if(NOT MORC_NO_SQLITE)
    add_library(sqlite3_vendored STATIC third_party/sqlite/sqlite3.c)
    target_include_directories(sqlite3_vendored PUBLIC third_party/sqlite)
    target_compile_definitions(sqlite3_vendored PRIVATE SQLITE_THREADSAFE=0 SQLITE_OMIT_LOAD_EXTENSION SQLITE_OMIT_SHARED_CACHE
        SQLITE_DEFAULT_MEMSTATUS=0 SQLITE_DQS=0 SQLITE_OMIT_DEPRECATED SQLITE_TEMP_STORE=2 SQLITE_OMIT_PROGRESS_CALLBACK)
endif()

add_library(morc_front STATIC
    src/diag/util.c
    src/diag/diag.c
    src/lexer/lexer.c
    src/ast/ast.c
    src/parser/parser.c
    src/sema/sema.c
    src/frontend/imports.c
    src/frontend/sqlscan.c
    src/runtime/db.c
    src/interp/interp.c
    src/vm/compiler.c
    src/vm/modfile.c
    src/vm/vm.c)
target_include_directories(morc_front PUBLIC include)
if(UNIX)
    target_link_libraries(morc_front PUBLIC m)
endif()
if(MORC_NO_SQLITE)
    target_compile_definitions(morc_front PUBLIC MORC_NO_SQLITE)
else()
    target_link_libraries(morc_front PUBLIC sqlite3_vendored)
endif()
if(CMAKE_C_COMPILER_ID MATCHES "GNU|Clang")
    target_compile_options(morc_front PRIVATE -Wall -Wextra -Wpedantic)
endif()

add_executable(morc src/main.c)
target_link_libraries(morc PRIVATE morc_front)
if(CMAKE_C_COMPILER_ID MATCHES "GNU|Clang")
    target_compile_options(morc PRIVATE -Wall -Wextra -Wpedantic)
endif()

# Front-end (lexer, parser, AST, diagnostik) + analisis semantik/tipe statis + interpreter pohon-AST dasar. Backend/VM belum ada.
enable_testing()
add_test(NAME spec_front_end
    COMMAND sh ${CMAKE_SOURCE_DIR}/tests/run_spec.sh $<TARGET_FILE:morc>
    WORKING_DIRECTORY ${CMAKE_SOURCE_DIR})
