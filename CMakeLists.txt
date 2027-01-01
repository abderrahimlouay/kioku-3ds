cmake_minimum_required(VERSION 3.20)
project(kioku C CXX)
set(CMAKE_C_STANDARD 11)
set(CMAKE_C_EXTENSIONS ON)
set(CMAKE_CXX_STANDARD 14)
set(CMAKE_C_FLAGS_RELEASE "-O2")
set(CMAKE_CXX_FLAGS_RELEASE "-Os")
add_compile_options(-ffunction-sections -fdata-sections)
set(PORTLIBS ${DEVKITPRO}/portlibs/3ds)

add_library(sqlite STATIC third_party/sqlite/sqlite3.c)
target_compile_definitions(sqlite PRIVATE SQLITE_OS_OTHER=1 SQLITE_THREADSAFE=0 SQLITE_OMIT_WAL SQLITE_OMIT_LOAD_EXTENSION
    SQLITE_DEFAULT_MEMSTATUS=0 SQLITE_TEMP_STORE=3 SQLITE_OMIT_DEPRECATED SQLITE_MAX_EXPR_DEPTH=0)
target_compile_options(sqlite PRIVATE -w)
add_library(harfbuzz STATIC third_party/harfbuzz/src/harfbuzz.cc)
target_compile_definitions(harfbuzz PRIVATE HB_NO_MT HB_NO_MMAP HB_NO_SETLOCALE HB_NO_ATEXIT HB_LEAN)
target_compile_options(harfbuzz PRIVATE -w -fno-exceptions -fno-rtti -fno-threadsafe-statics)

file(GLOB SOURCES CONFIGURE_DEPENDS src/core/*.c src/ui/*.c)
add_executable(kioku ${SOURCES})
target_compile_options(kioku PRIVATE -Wall)
target_include_directories(kioku PRIVATE third_party/sqlite third_party/harfbuzz/src third_party/stb third_party/dr_libs
    ${PORTLIBS}/include ${PORTLIBS}/include/freetype2 ${PORTLIBS}/include/fribidi ${PORTLIBS}/include/opus)
target_link_options(kioku PRIVATE -Wl,--gc-sections)
target_link_libraries(kioku PRIVATE sqlite harfbuzz freetype fribidi turbojpeg opusfile opus ogg png16 bz2 zstd z citro2d citro3d ctru m)

dkp_add_asset_target(romfs ${CMAKE_CURRENT_BINARY_DIR}/romfs)
ctr_generate_smdh(kioku.smdh NAME "Kioku" DESCRIPTION "Flashcards that open Anki decks" AUTHOR "abderrahimlouay" VERSION "0.2" ICON ${CMAKE_CURRENT_SOURCE_DIR}/assets/icon.png)
ctr_create_3dsx(kioku SMDH kioku.smdh ROMFS romfs)
