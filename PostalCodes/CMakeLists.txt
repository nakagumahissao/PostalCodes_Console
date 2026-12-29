cmake_minimum_required(VERSION 3.20)

project(PostalCodes LANGUAGES CXX)

add_executable(PostalCodes
    "PostalCodes.cpp"
    "PostalCodes.h"
)

if(MSVC)
    find_package(unofficial-sqlite3 CONFIG REQUIRED)
elseif(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
    find_package(SQLite3 REQUIRED)
endif()

if(MSVC)
    target_link_libraries(PostalCodes PRIVATE
        unofficial::sqlite3::sqlite3
    )
elseif(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
    target_link_libraries(PostalCodes PRIVATE
        SQLite3::SQLite3
    )
endif()

set_target_properties(PostalCodes PROPERTIES
    CXX_STANDARD 23
    CXX_STANDARD_REQUIRED ON
    CXX_EXTENSIONS OFF
)

add_custom_command(TARGET PostalCodes POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
            "${CMAKE_CURRENT_SOURCE_DIR}/PostalCodes.db"
            "$<TARGET_FILE_DIR:PostalCodes>/PostalCodes.db"
)
if(MSVC)
    target_compile_options(PostalCodes PRIVATE /W4 /permissive-)
endif()