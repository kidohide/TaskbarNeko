cmake_minimum_required(VERSION 3.21)
project(TaskbarNeko LANGUAGES CXX RC)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
add_compile_definitions(UNICODE _UNICODE NOMINMAX WIN32_LEAN_AND_MEAN _WIN32_WINNT=0x0A00)
if(MSVC)
    add_compile_options("$<$<COMPILE_LANGUAGE:CXX>:/W4;/utf-8;/permissive-;/GS;/guard:cf>")
    add_link_options(/DYNAMICBASE /HIGHENTROPYVA /NXCOMPAT /GUARD:CF)
endif()
include_directories(src)

add_executable(PackGifs tools/PackGifs.cpp)
target_link_libraries(PackGifs PRIVATE windowscodecs ole32)

file(GLOB relax CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/resource/cat_relax/*.gif")
if(NOT relax)
    message(FATAL_ERROR "No GIFs in resource/cat_relax")
endif()
set(gifs)
foreach(name walk brisk_walk run sprint)
    list(APPEND gifs "${CMAKE_CURRENT_SOURCE_DIR}/resource/cat_${name}.gif")
endforeach()
list(APPEND gifs ${relax})
# Also invalidate the pack when a GIF is removed.
file(CONFIGURE OUTPUT gif-list.txt CONTENT "@gifs@")
add_custom_command(
    OUTPUT cats.rc cats.bin
    COMMAND PackGifs ${gifs}
    DEPENDS PackGifs ${gifs} "${CMAKE_CURRENT_BINARY_DIR}/gif-list.txt"
    COMMENT "Compositing GIF frames and preparing 128px alpha masks"
    VERBATIM)

add_executable(TaskbarNeko WIN32 src/TaskbarNeko.cpp resource/TaskbarNeko.rc cats.rc)
target_include_directories(TaskbarNeko PRIVATE resource "${CMAKE_CURRENT_BINARY_DIR}")
target_link_libraries(TaskbarNeko PRIVATE user32 gdi32 shell32 ole32 dwmapi comctl32)
if(MSVC)
    target_compile_options(TaskbarNeko PRIVATE "$<$<AND:$<CONFIG:Release>,$<COMPILE_LANGUAGE:CXX>>:/GL;/Gy;/Gw;/Os;/GR->")
    target_link_options(TaskbarNeko PRIVATE "$<$<CONFIG:Release>:/LTCG;/OPT:REF;/OPT:ICF;/INCREMENTAL:NO>")
endif()
