# 冒烟测试：零依赖自研 runner（DocLite 同款口径）
# 三个套件：
#   test_engine_stub —— C ABI 契约（空表模式，数据无关）
#   test_mixer       —— 混输裁决（真实极点数据，TL_DICT_DIR 指向源码树 dict/）
#   test_user        —— 用户词典/配置（T-008/T-009，写入临时目录 ut-*）
enable_testing()

add_executable(smoke
    smoke/test_main.cpp
    smoke/test_engine_stub.cpp
    smoke/test_mixer.cpp
    smoke/test_user.cpp
)
target_link_libraries(smoke PRIVATE typelite)
target_compile_definitions(smoke PRIVATE
    TL_DICT_DIR="${CMAKE_SOURCE_DIR}/dict"
)

add_test(NAME smoke COMMAND smoke)
