cmake_minimum_required(VERSION 3.16)

if(NOT DEFINED CMAKE_TOOLCHAIN_FILE)
  if(DEFINED ENV{VITASDK})
    set(CMAKE_TOOLCHAIN_FILE "$ENV{VITASDK}/share/vita.toolchain.cmake" CACHE PATH "toolchain file")
  else()
    message(FATAL_ERROR "Please define VITASDK to point to your SDK path!")
  endif()
endif()

project(uahub C)
include("$ENV{VITASDK}/share/vita.cmake" REQUIRED)

set(VITA_APP_NAME "PS Vita UA Hub")
set(VITA_TITLEID  "UAHB00001")
set(VITA_VERSION  "01.00")
set(HUB_VERSION   "1.0.1" CACHE STRING "Version the app reports (User-Agent, stats, self-update)")

set(CMAKE_C_FLAGS "${CMAKE_C_FLAGS} -std=gnu11 -O2 -Wall")

add_compile_definitions(
  XD3_ENCODER=0 SECONDARY_DJW=1 SECONDARY_FGK=0 SECONDARY_LZMA=0
  XD3_MAIN=0 REGRESSION_TEST=0 SHELL_TESTS=0 EXTERNAL_COMPRESSION=0 VCDIFF_TOOLS=0
  XD3_USE_LARGEFILE64=1 SIZEOF_SIZE_T=4 SIZEOF_UNSIGNED_LONG_LONG=8
)

include_directories(src core vendor/cjson vendor/xdelta3)

add_executable(${PROJECT_NAME}
  src/main.c
  src/app.c
  src/screens.c
  src/images.c
  src/net.c
  src/vita.c
  src/ui/gfx.c
  src/ui/ime.c
  src/ui/input.c
  src/ui/widgets.c
  core/view.c
  core/catalog.c
  core/fsx.c
  core/games.c
  core/install.c
  core/sfo.c
  core/state.c
  core/taicfg.c
  core/vcd.c
  core/vpk.c
  vendor/cjson/cJSON.c
  vendor/xdelta3/xdelta3.c
)
target_compile_definitions(${PROJECT_NAME} PRIVATE HUB_VERSION="${HUB_VERSION}")

target_link_libraries(${PROJECT_NAME}
  vita2d freetype png jpeg bz2 curl ssl crypto z zstd pthread
  SceGxm_stub
  SceDisplay_stub
  SceCommonDialog_stub
  SceTouch_stub
  SceSysmem_stub
  SceAppMgr_stub
  SceAppUtil_stub
  SceCtrl_stub
  SceDisplay_stub
  SceHttp_stub
  SceIofilemgr_stub
  SceNet_stub
  SceNetCtl_stub
  ScePromoterUtil_stub
  ScePower_stub
  SceRtc_stub
  SceSsl_stub
  SceSysmodule_stub
  SceVshBridge_stub
  SceKernelModulemgr_stub
  c m
)

vita_create_self(eboot.bin ${PROJECT_NAME} UNSAFE)

vita_create_vpk(${PROJECT_NAME}.vpk ${VITA_TITLEID} eboot.bin
  VERSION ${VITA_VERSION}
  NAME ${VITA_APP_NAME}
  FILE res/cacert.pem cacert.pem
  FILE res/sce_sys/icon0.png sce_sys/icon0.png
  FILE res/sce_sys/livearea/contents/bg.png sce_sys/livearea/contents/bg.png
  FILE res/sce_sys/livearea/contents/startup.png sce_sys/livearea/contents/startup.png
  FILE res/sce_sys/livearea/contents/template.xml sce_sys/livearea/contents/template.xml
  FILE res/repatch.skprx res/repatch.skprx
  FILE res/logo.png res/logo.png
  FILE res/fonts/Manrope-Regular.ttf res/fonts/Manrope-Regular.ttf
  FILE res/fonts/Manrope-SemiBold.ttf res/fonts/Manrope-SemiBold.ttf
  FILE res/fonts/Manrope-Bold.ttf res/fonts/Manrope-Bold.ttf
  FILE res/fonts/Manrope-ExtraBold.ttf res/fonts/Manrope-ExtraBold.ttf
  FILE res/fonts/OFL.txt res/fonts/OFL.txt
)
