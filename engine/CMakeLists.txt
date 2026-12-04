# TypeLite 核心引擎
# 纯 C++17、零第三方依赖，只允许标准库。
# 平台接入层（TSF / IMKit / Fcitx5）仅允许通过 include/typelite/im.h 调用。
add_library(typelite STATIC
    src/service.cpp
)

target_include_directories(typelite PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/include)
