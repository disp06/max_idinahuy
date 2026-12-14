cmake_minimum_required(VERSION 3.16)
if(NOT DEFINED CMAKE_TOOLCHAIN_FILE)
 set(CMAKE_TOOLCHAIN_FILE "$ENV{VITASDK}/share/vita.toolchain.cmake" CACHE PATH "toolchain")
endif()
project(maxim_vita C)
include("$ENV{VITASDK}/share/vita.cmake" REQUIRED)
set(VITA_MKSFOEX_FLAGS "-d ATTRIBUTE2=12")
set(CMAKE_C_FLAGS "${CMAKE_C_FLAGS} -O2 -Wall -Wextra -Wno-unused-parameter -fcommon")
add_executable(maxim src/main.c src/compat.c src/voice.c src/sync.c vendor/so_util.c)
# vita-elf-create (vita-toolchain 2026.08) crashes with heap corruption on the
# -O1/-O2/-Os output of sync.c. sync.c is only used for data downloads and
# hashing, so it is built unoptimized to keep the .vpk packaging working.
set_source_files_properties(src/sync.c PROPERTIES COMPILE_FLAGS "-O0")
target_include_directories(maxim PRIVATE src vendor)
target_link_libraries(maxim vita2d freetype png jpeg z bz2 m kubridge_stub SceDisplay_stub SceGxm_stub SceSysmodule_stub SceCtrl_stub SceTouch_stub SceAudio_stub SceAppMgr_stub ScePower_stub SceCommonDialog_stub SceKernelThreadMgr_stub SceIofilemgr_stub SceLibKernel_stub SceNet_stub SceNetCtl_stub SceHttp_stub)
vita_create_self(eboot.bin maxim UNSAFE)
vita_create_vpk(MaximVita-0.2.4-reader.vpk MAXM00001 eboot.bin VERSION 02.04 NAME "Maxim Reader" FILE assets/font.ttf font.ttf FILE assets/letters.bin letters.bin
 FILE assets/icon0.png sce_sys/icon0.png
 FILE assets/pic0.png sce_sys/pic0.png
 FILE assets/livearea/bg0.png sce_sys/livearea/contents/bg0.png
 FILE assets/livearea/startup.png sce_sys/livearea/contents/startup.png
 FILE assets/livearea/template.xml sce_sys/livearea/contents/template.xml)
