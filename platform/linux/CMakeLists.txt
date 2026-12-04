# TypeLite ibus 引擎（阶段 2 · Linux）
# 依赖：libibus-1.0-dev（pkg-config ibus-1.0）；由根 CMakeLists 的
# TL_BUILD_IBUS=ON 开启（默认 OFF，CI/其它平台不受影响）。
find_package(PkgConfig REQUIRED)
pkg_check_modules(IBUS REQUIRED ibus-1.0)

add_executable(typelite-ibus-engine typelite-ibus.c)
target_link_libraries(typelite-ibus-engine PRIVATE typelite ${IBUS_LIBRARIES})
target_include_directories(typelite-ibus-engine PRIVATE ${IBUS_INCLUDE_DIRS})
# GObject 类型样板的 casts 在 -Wpedantic 下会叫，接入层豁免该告警集
if (CMAKE_CXX_FLAGS MATCHES "Wpedantic" OR CMAKE_C_FLAGS MATCHES "Wpedantic")
    target_compile_options(typelite-ibus-engine PRIVATE -Wno-pedantic)
endif()

# component 注册文件：exec = 用户级安装路径（tools/install-user.sh 部署到该处）。
# 文件名必须 .xml：ibus registry 只认 .xml 后缀（ibusregistry.c load_in_dir）。
if (DEFINED ENV{HOME} AND NOT "$ENV{HOME}" STREQUAL "")
    set(ENGINE_EXEC "$ENV{HOME}/.local/libexec/typelite-ibus-engine")
else()
    set(ENGINE_EXEC "/usr/local/libexec/typelite-ibus-engine")
endif()
set(ENGINE_VERSION "${PROJECT_VERSION}")
configure_file(typelite.component.in typelite.xml @ONLY)

# tl-sendkey：开发期按键注入器（同目录 tl-sendkey.cmake）
include(tl-sendkey.cmake)
