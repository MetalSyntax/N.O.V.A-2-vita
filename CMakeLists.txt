cmake_minimum_required(VERSION 3.14)

if (NOT DEFINED ENV{VITASDK} AND NOT DEFINED CMAKE_TOOLCHAIN_FILE)
  message(FATAL_ERROR "Please define VITASDK env var to point to your SDK path or set CMAKE_TOOLCHAIN_FILE.")
endif ()

set(CMAKE_TOOLCHAIN_FILE "$ENV{VITASDK}/share/vita.toolchain.cmake" CACHE PATH "Toolchain file")

project(nova2 C CXX)

include("${VITASDK}/share/vita.cmake" REQUIRED)

# Vita application configuration
set(VITA_APP_NAME "N.O.V.A 2")
set(VITA_TITLEID "PSVNOVA02")
set(VITA_VPKNAME "nova2")
set(VITA_VERSION "01.10")
set(VITA_MKSFOEX_FLAGS "-d ATTRIBUTE2=12")

# Optional: used for "send" and "dump" targets
set(PSVITAIP "192.168.3.15" CACHE STRING "PSVita IP (for FTP access)")
set(PARSECOREPATH "$ENV{PARSECOREPATH}" CACHE STRING "vita-parse-core main.py")

# Game-specific definitions
set(DATA_PATH "ux0:data/nova2/" CACHE STRING "Path to data (with trailing /)")
set(SO_PATH "${DATA_PATH}libnova2.so" CACHE STRING "Path to .so")
add_definitions(-DDATA_PATH="${DATA_PATH}" -DSO_PATH="${SO_PATH}")

option(USE_SCELIBC_IO "Use SceLibcBridge for IO and some other std functions" ON)
if (USE_SCELIBC_IO)
  add_definitions(-DUSE_SCELIBC_IO)
endif()

set(SHADER_FORMAT "GLSL" CACHE STRING "Preferred shader format (one of 'GLSL', 'CG', 'GXP')")
if (${SHADER_FORMAT} STREQUAL "GLSL")
  add_definitions(-DUSE_GLSL_SHADERS)
elseif (${SHADER_FORMAT} STREQUAL "CG")
  add_definitions(-DUSE_CG_SHADERS)
elseif (${SHADER_FORMAT} STREQUAL "GXP")
  add_definitions(-DUSE_GXP_SHADERS)
else()
  message(FATAL_ERROR "SHADER_FORMAT option can only be one of: 'GLSL', 'CG', 'GXP'")
endif()

set(valid_dump_formats GLSL CG)
option(DUMP_COMPILED_SHADERS "When using GLSL or CG shader format, cache compiled shaders on disk" ON)
if (DUMP_COMPILED_SHADERS)
  if (SHADER_FORMAT IN_LIST valid_dump_formats)
    add_definitions(-DDUMP_COMPILED_SHADERS)
  else()
    message(WARNING "DUMP_COMPILED_SHADERS has no effect for the chosen shader format ${SHADER_FORMAT}")
  endif()
endif()

# Unique debug definition for loader's logging to not interfere with anything
if (CMAKE_BUILD_TYPE STREQUAL "Debug")
  add_definitions(-DDEBUG_SOLOADER)
  # Uncomment this for verbose FalsoJNI logging:
  #add_definitions(-DFALSOJNI_DEBUGLEVEL=0)
endif()

# makes sincos, sincosf, etc. visible
add_definitions(-D_GNU_SOURCE -D__POSIX_VISIBLE=999999)

set(CMAKE_C_FLAGS "${CMAKE_C_FLAGS} -Wl,-q -O3 -g -ffast-math -mfloat-abi=softfp -Wno-deprecated")
set(CMAKE_CXX_FLAGS "${CMAKE_C_FLAGS} -std=gnu++20 -Wno-write-strings -Wno-psabi")

add_executable(${CMAKE_PROJECT_NAME}
               source/main.c
               source/crash_guard.c
               source/crash_guard_cxx.cpp
               source/video.cpp
               source/video_avc.c
               source/dynlib.c
               source/java.c
               source/patch.c
               source/port_menu.c
               source/utils/font8x8.c
               source/generated_jni_stubs.c
               source/jni_impl.c
               source/audiotrack.c
               source/reimpl/bits/_ctype.c
               source/reimpl/atc.c
               source/reimpl/egl.c
               source/reimpl/errno.c
               source/reimpl/io.c
               source/reimpl/log.c
               source/reimpl/mem.c
               source/reimpl/pthr.c
               source/reimpl/sys.c
               source/reimpl/time64.c
               source/reimpl/asset_manager.cpp
               source/utils/dialog.c
               source/utils/glutil.c
               source/utils/init.c
               source/utils/logger.c
               source/utils/settings.c
               source/utils/utils.c
               lib/falso_jni/FalsoJNI.c
               lib/falso_jni/FalsoJNI_ImplBridge.c
               lib/falso_jni/FalsoJNI_Logger.c
               lib/falso_jni/converter.c
               lib/sha1/sha1.c
               lib/fios/fios.c
               lib/so_util/so_util.c)

# vitaGL built from the vendored source (lib/vitagl, Makefile renamed to
# vitagl.mk because the toolkit copies sources through a "Makefile" ignore
# rule; copied from the shipped
# GT-Racing-Motor-Academy-HD-vita port: already patched for this vitasdk, no
# egl.c). Same flags as every working Gameloft port here (Asphalt 5/6,
# GT Racing, BiA2), plus LOG_ERRORS=1 so shader/patcher errors reach the log
# through vgl_log() (glutil.c) while we bring up rendering, plus the
# DH2-hardware-proven SAFE speedhack set (2026-09-25): MATH/CIRCULAR_POOL/
# SAMPLERS/UBOS/NO_TEX_COMBINER are CPU-only (no GPU submission or GPU-memory
# behavior change) and worth 5-6 -> 20-25 FPS on the same glitch/GLES2 engine
# family; libnova2 is shader-path (glUseProgram/glVertexAttribPointer, only
# glLoadIdentity/glMatrixMode as FFP imports) so the FFP-only hacks are no-ops
# for it. DRAW_SPEEDHACK stays at 2 (1 "may cause crashes" per vitaGL README).
# Explicitly NOT included (same reasoning as DH2): DEPTH_STENCIL_HACK (UI
# needs real stencil), PRIMITIVES/READBACKS/BUFFERS/INDICES/TEXTURE_UPLOADS
# (GPU-path risks), ARM overclock beyond 444 (stays stock-safe).
set(VITAGL_MAKE_FLAGS "SOFTFP_ABI=1 NO_DEBUG=1 LOG_ERRORS=1 HAVE_SHADER_CACHE=1 NO_SPLASHSCREEN=1 DRAW_SPEEDHACK=2 HAVE_GLSL_UBOS=1 SAMPLERS_SPEEDHACK=1 MATH_SPEEDHACK=1 CIRCULAR_POOL_SPEEDHACK=1 NO_TEX_COMBINER=1"
    CACHE STRING "make flags for lib/vitagl")
separate_arguments(VITAGL_MAKE_ARGS UNIX_COMMAND "${VITAGL_MAKE_FLAGS}")
set(VITAGL_DIR ${CMAKE_SOURCE_DIR}/lib/vitagl)
set(VITAGL_LIB ${VITAGL_DIR}/libvitaGL.a)

# Full vitaGL rebuild whenever the flags change.
set(VITAGL_FLAGS_STAMP ${CMAKE_BINARY_DIR}/vitagl_flags.stamp)
set(vitagl_old_flags "")
if (EXISTS ${VITAGL_FLAGS_STAMP})
  file(READ ${VITAGL_FLAGS_STAMP} vitagl_old_flags)
endif()
if (NOT vitagl_old_flags STREQUAL VITAGL_MAKE_FLAGS)
  file(GLOB_RECURSE vitagl_stale_objs ${VITAGL_DIR}/source/*.o)
  file(REMOVE ${vitagl_stale_objs} ${VITAGL_LIB})
  file(WRITE ${VITAGL_FLAGS_STAMP} "${VITAGL_MAKE_FLAGS}")
endif()

add_custom_target(vitaGL_build
                  COMMAND make -C ${VITAGL_DIR} -f vitagl.mk -j1 ${VITAGL_MAKE_ARGS}
                  BYPRODUCTS ${VITAGL_LIB}
                  COMMENT "Building vitaGL")
add_library(vitaGL STATIC IMPORTED)
set_target_properties(vitaGL PROPERTIES IMPORTED_LOCATION ${VITAGL_LIB})
add_dependencies(${CMAKE_PROJECT_NAME} vitaGL_build)

add_subdirectory(lib/libc_bridge)
add_dependencies(${CMAKE_PROJECT_NAME} SceLibcBridge)

add_subdirectory("/Volumes/TOSHIBA EXT/PSVITA Develop/menu-extras-vita" vita_extras_menu)

target_include_directories(${CMAKE_PROJECT_NAME} SYSTEM BEFORE
                           PUBLIC ${CMAKE_SOURCE_DIR}/lib/vitagl/source
                           PUBLIC ${CMAKE_SOURCE_DIR}/lib
                           )

target_include_directories(${CMAKE_PROJECT_NAME}
                           PUBLIC ${CMAKE_SOURCE_DIR}/source
                           )

target_link_libraries(${CMAKE_PROJECT_NAME}
                      vita_extras_menu
                      -Wl,--wrap=abort
                      -Wl,--whole-archive pthread -Wl,--no-whole-archive
                      stdc++
                      vitaGL
                      vitashark
                      SceShaccCgExt
                      taihen_stub
                      SceShaccCg_stub
                      z
                      m
                      ScePgf_stub
                      mathneon
                      kubridge_stub
                      ${CMAKE_BINARY_DIR}/lib/libc_bridge/stubs/libSceLibcBridge_stub.a
                      SceHid_stub
                      SceTouch_stub
                      SceMotion_stub
                      SceAppMgr_stub
                      SceAppUtil_stub
                      SceRtc_stub
                      SceAudio_stub
                      SceAvPlayer_stub
                      SceVideodec_stub
                      avcodec
                      avutil
                      swresample
                      mp3lame
                      SceSysmodule_stub
                      SceAudioIn_stub
                      SceCommonDialog_stub
                      SceDisplay_stub
                      SceKernelDmacMgr_stub
                      SceFios2_stub
                      SceCtrl_stub
                      SceGxm_stub
                      ScePower_stub
                      SceTouch_stub
                      SceVshBridge_stub
                      )

vita_create_self(eboot.bin ${CMAKE_PROJECT_NAME} UNSAFE NOASLR)
vita_create_vpk(${VITA_VPKNAME}.vpk ${VITA_TITLEID} eboot.bin
                VERSION ${VITA_VERSION}
                NAME ${VITA_APP_NAME}
                FILE ${CMAKE_SOURCE_DIR}/extras/cpuinfo cpuinfo
                ${CMAKE_SOURCE_DIR}/extras/meminfo meminfo
                ${CMAKE_SOURCE_DIR}/extras/livearea/icon0.png sce_sys/icon0.png
                ${CMAKE_SOURCE_DIR}/extras/livearea/startup.png sce_sys/livearea/contents/startup.png
                ${CMAKE_SOURCE_DIR}/extras/livearea/bg0.png sce_sys/livearea/contents/bg0.png
                ${CMAKE_SOURCE_DIR}/extras/livearea/template.xml sce_sys/livearea/contents/template.xml
                ${CMAKE_SOURCE_DIR}/extras/manual/en/001.png sce_sys/manual/001.png
                ${CMAKE_SOURCE_DIR}/extras/manual/en/002.png sce_sys/manual/002.png
                ${CMAKE_SOURCE_DIR}/extras/manual/en/003.png sce_sys/manual/003.png
                ${CMAKE_SOURCE_DIR}/extras/manual/en/001.png sce_sys/manual/01/001.png
                ${CMAKE_SOURCE_DIR}/extras/manual/en/002.png sce_sys/manual/01/002.png
                ${CMAKE_SOURCE_DIR}/extras/manual/en/003.png sce_sys/manual/01/003.png
                ${CMAKE_SOURCE_DIR}/extras/manual/en/001.png sce_sys/manual/18/001.png
                ${CMAKE_SOURCE_DIR}/extras/manual/en/002.png sce_sys/manual/18/002.png
                ${CMAKE_SOURCE_DIR}/extras/manual/en/003.png sce_sys/manual/18/003.png
                ${CMAKE_SOURCE_DIR}/extras/manual/es/001.png sce_sys/manual/03/001.png
                ${CMAKE_SOURCE_DIR}/extras/manual/es/002.png sce_sys/manual/03/002.png
                ${CMAKE_SOURCE_DIR}/extras/manual/es/003.png sce_sys/manual/03/003.png
                ${CMAKE_SOURCE_DIR}/extras/manual/pt/001.png sce_sys/manual/07/001.png
                ${CMAKE_SOURCE_DIR}/extras/manual/pt/002.png sce_sys/manual/07/002.png
                ${CMAKE_SOURCE_DIR}/extras/manual/pt/003.png sce_sys/manual/07/003.png
                ${CMAKE_SOURCE_DIR}/extras/manual/pt/001.png sce_sys/manual/17/001.png
                ${CMAKE_SOURCE_DIR}/extras/manual/pt/002.png sce_sys/manual/17/002.png
                ${CMAKE_SOURCE_DIR}/extras/manual/pt/003.png sce_sys/manual/17/003.png
                )

add_custom_target(send
                  COMMAND echo destroy | nc ${PSVITAIP} 1338
                  COMMAND echo destroy | nc ${PSVITAIP} 1338
                  COMMAND curl -T eboot.bin ftp://${PSVITAIP}:1337/ux0:/app/${VITA_TITLEID}/
                  COMMAND echo launch ${VITA_TITLEID} | nc ${PSVITAIP} 1338
                  DEPENDS ${VITA_VPKNAME}.vpk-vpk
                  )

add_custom_target(send_kvdb
                  COMMAND echo destroy | nc ${PSVITAIP} 1338
                  COMMAND curl -T eboot.bin ftp://${PSVITAIP}:1337/ux0:/app/${VITA_TITLEID}/
                  COMMAND echo launch ux0:/app/${VITA_TITLEID}/eboot.bin | nc ${PSVITAIP} 1338
                  DEPENDS ${VITA_VPKNAME}.vpk-vpk
                  )

add_custom_target(dump
                  COMMAND ${CMAKE_SOURCE_DIR}/extras/scripts/get_dump.sh ${PSVITAIP}
                  COMMAND python3 ${PARSECOREPATH} coredump ${CMAKE_PROJECT_NAME}
                  )

add_custom_target(reboot
                  COMMAND echo reboot | nc ${PSVITAIP} 1338
                  )
