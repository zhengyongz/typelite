# 冒烟测试：零依赖自研 runner（DocLite 同款口径）
enable_testing()

add_executable(smoke
    smoke/test_main.cpp
    smoke/test_engine_stub.cpp
)
target_link_libraries(smoke PRIVATE typelite)

add_test(NAME smoke COMMAND smoke)
