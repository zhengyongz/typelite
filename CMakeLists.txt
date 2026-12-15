cmake_minimum_required(VERSION 3.16)
project(TypeLite VERSION 0.0.1 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

if (MSVC)
    add_compile_options(/W4)
    # 全工程静态 CRT：Windows 产物零 VC redist 依赖（引擎与平台层必须
    # 一致，局部设置会造成 MT/MD 混链 LNK2038——2026-12-15 CI 实证）
    set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
else()
    add_compile_options(-Wall -Wextra)
endif()

# 阶段 2：引擎 + imrepl（POSIX raw 终端，Windows 不构建）+ 测试 +
# Linux ibus 接入层（TL_BUILD_IBUS=ON 时，需 libibus-1.0-dev）。
# 阶段 3：Windows 接入层（D-021：TSF DLL + server + IPC；纯 Windows
# SDK 零外部依赖，Win32 自动构建，CI build job + ctest 覆盖）。
# macOS 接入层在阶段 4 加入构建。
option(TL_BUILD_IBUS "Build the Linux ibus engine (needs libibus-1.0-dev)" OFF)
enable_testing()
add_subdirectory(engine)
if (NOT WIN32)
    add_subdirectory(imrepl)
endif()
add_subdirectory(tests)
if (TL_BUILD_IBUS)
    if (NOT UNIX)
        message(FATAL_ERROR "TL_BUILD_IBUS 仅支持 Linux/UNIX")
    endif()
    add_subdirectory(platform/linux)
endif()
if (WIN32)
    add_subdirectory(platform/win)
endif()
