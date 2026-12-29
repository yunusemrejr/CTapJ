cmake_minimum_required(VERSION 3.21)
project(@@{app.pkg} VERSION @@{app.version_numbers} LANGUAGES @@{?lang.c:C}@@{?lang.cpp:CXX})

if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
    set(CMAKE_BUILD_TYPE Release)
endif()
@@if lang.c
set(CMAKE_C_STANDARD @@{lang.ver})
@@else
set(CMAKE_CXX_STANDARD @@{lang.ver})
@@end
# An older compiler falls back to the newest standard it knows.

file(GLOB SOURCES CONFIGURE_DEPENDS src/*.@@{?lang.c:c}@@{?lang.cpp:cpp})
add_executable(app ${SOURCES})
set_target_properties(app PROPERTIES OUTPUT_NAME "@@{app.slug}")
if(MSVC)
    target_compile_options(app PRIVATE /W4 /utf-8)
else()
    target_compile_options(app PRIVATE -Wall -Wextra)
endif()
if(WIN32)
    target_compile_definitions(app PRIVATE _WIN32_WINNT=0x0A00)
@@if web || use.port_scan || use.dns_lookup
    target_link_libraries(app PRIVATE ws2_32)
@@end
endif()
@@if web || use.port_scan || lang.cpp

find_package(Threads REQUIRED)
target_link_libraries(app PRIVATE Threads::Threads)
@@end
@@if db.sqlite

find_package(SQLite3 REQUIRED)
target_link_libraries(app PRIVATE SQLite::SQLite3)
@@elif db.odbc

find_package(ODBC REQUIRED)
target_link_libraries(app PRIVATE ODBC::ODBC)
@@end
@@if gui && lang.c

find_package(PkgConfig REQUIRED)
pkg_check_modules(GTK REQUIRED IMPORTED_TARGET gtk4)
target_link_libraries(app PRIVATE PkgConfig::GTK)
@@elif gui

set(CMAKE_AUTOMOC ON)
find_package(Qt6 REQUIRED COMPONENTS Widgets)
target_link_libraries(app PRIVATE Qt6::Widgets)
set_target_properties(app PROPERTIES WIN32_EXECUTABLE ON)
@@end
@@if lang.c
if(UNIX)
    target_link_libraries(app PRIVATE m)
endif()
@@end

install(TARGETS app RUNTIME DESTINATION bin)
