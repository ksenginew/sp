cmake_minimum_required(VERSION 3.10.0)
project(sp VERSION 0.1.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

add_library(sqlite3 STATIC ${CMAKE_CURRENT_SOURCE_DIR}/include/sqlite3/sqlite3.c)
target_include_directories(sqlite3 PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/include/sqlite3)
# target_link_libraries(kv INTERFACE sqlite3)

add_executable(sp ${CMAKE_CURRENT_SOURCE_DIR}/src/main.cpp)
target_link_libraries(sp PRIVATE sqlite3)
target_include_directories(sp PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/src)

if(MSVC)
    target_compile_options(sp PRIVATE /W4)
else()
    target_compile_options(sp PRIVATE -Wall -Wextra -Wpedantic)
endif()
