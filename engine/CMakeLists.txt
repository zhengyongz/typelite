# TypeLite 核心引擎
# 纯 C++17、零第三方依赖，只允许标准库。
# 平台接入层（TSF / IMKit / Fcitx5）仅允许通过 include/typelite/im.h 调用。
# src/ 内部头文件不进 include/（公共边界只有 C ABI）。
add_library(typelite STATIC
    src/service.cpp
    src/dict_store.cpp
    src/json.cpp
    src/config.cpp
    src/user_dict.cpp
    src/mixer.cpp
)

target_include_directories(typelite PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/include)
