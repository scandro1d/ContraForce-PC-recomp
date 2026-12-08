cmake_minimum_required(VERSION 3.20)
project(ContraForceRecomp C)

set(CMAKE_C_STANDARD 11)
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")

set(SDL2_DIR_ROOT ${CMAKE_SOURCE_DIR}/third_party/SDL2)
set(GEN_DIR ${CMAKE_SOURCE_DIR}/gen CACHE PATH "Directory with recompiled sources")
file(GLOB GEN_SRC CONFIGURE_DEPENDS ${GEN_DIR}/cf_gen_*.c)
list(APPEND GEN_SRC ${GEN_DIR}/cf_table.c ${GEN_DIR}/cf_interp.c)

# clang-cl (preferred) or plain MSVC cl
set(CF_CLANG OFF)
if(CMAKE_C_COMPILER_ID STREQUAL "Clang")
  set(CF_CLANG ON)
endif()
if(MSVC)
  add_compile_options(/utf-8 -D_CRT_SECURE_NO_WARNINGS)
  if(CF_CLANG)
    add_compile_options(-Wno-unused-parameter -Wno-sign-compare)
  endif()
endif()

# generated code: large and warning-heavy by nature
add_library(cf_gen STATIC ${GEN_SRC})
target_include_directories(cf_gen PRIVATE src)
if(CF_CLANG)
  target_compile_options(cf_gen PRIVATE -Wno-everything)
else()
  target_compile_options(cf_gen PRIVATE /W0 /bigobj)
endif()

set(CORE_SRC src/rt.c src/ppu.c src/apu.c src/cart.c src/widescreen.c)

add_executable(ContraForce WIN32
  src/main.c src/config.c src/menu.c src/video.c src/viewer.c src/input_map.c ${CORE_SRC} src/app.rc)
set_target_properties(ContraForce PROPERTIES OUTPUT_NAME "ContraForce")
target_include_directories(ContraForce PRIVATE src ${SDL2_DIR_ROOT}/include)
target_link_libraries(ContraForce PRIVATE cf_gen
  ${SDL2_DIR_ROOT}/lib/x64/SDL2.lib ${SDL2_DIR_ROOT}/lib/x64/SDL2main.lib opengl32 shell32 comdlg32 ole32 windowscodecs)
add_custom_command(TARGET ContraForce POST_BUILD
  COMMAND ${CMAKE_COMMAND} -E copy_if_different ${SDL2_DIR_ROOT}/lib/x64/SDL2.dll $<TARGET_FILE_DIR:ContraForce>)

# headless core check (no SDL): build\...\cf_coretest.exe ROM FRAMES [press] [ext] [i]
add_executable(cf_coretest src/coretest.c ${CORE_SRC})
target_include_directories(cf_coretest PRIVATE src)
target_link_libraries(cf_coretest PRIVATE cf_gen)
