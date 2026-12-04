cmake_minimum_required(VERSION 3.16)
project(TypeLite VERSION 0.0.1 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

if (MSVC)
    add_compile_options(/W4)
else()
    add_compile_options(-Wall -Wextra)
endif()

# 阶段 0：仅引擎 + 终端驱动器 + 测试。
# 三个平台接入层（platform/win、platform/mac、platform/linux）在各自阶段
# 到来时加入构建，避免未开始的代码拖累 CI。
enable_testing()
add_subdirectory(engine)
add_subdirectory(imrepl)
add_subdirectory(tests)
