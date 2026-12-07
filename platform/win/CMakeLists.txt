# Windows 接入层（阶段 3，D-021 架构：TSF DLL + server + 命名管道 IPC）
#
#   typelite-server —— 引擎宿主进程（T-030a）
#   tsf-probe      —— IPC 探针（T-030a；ctest 断言冒烟，自动拉起/关停
#                     server，即 server + IPC + 引擎端到端无头验证）
#   typelite-tsf   —— TSF 文本服务 DLL（T-030b/c 后续加入）
#
# 零第三方依赖：仅 Windows SDK。CI windows-latest 的 build job 会自动
# 构建并经 ctest 跑 tsf_probe 冒烟。

add_executable(typelite-server server.cpp)
target_link_libraries(typelite-server PRIVATE typelite shell32 ole32)
# /utf-8 仅 MSVC（clang/mingw 驱动不认）：源文件、引擎 ABI 字符串
# （UTF-8）按 UTF-8 解释，防 ACP 乱码
target_compile_options(typelite-server PRIVATE "$<$<CXX_COMPILER_ID:MSVC>:/utf-8>")

add_executable(tsf-probe tsf-probe.cpp)
# probe 是纯 IPC 客户端（不链引擎、不含引擎符号）：显式取 ABI 头路径
# ——不链 typelite 就不会传递其 PUBLIC include（CI 实测 C1083 教训）
target_include_directories(tsf-probe PRIVATE ${PROJECT_SOURCE_DIR}/engine/include)
target_compile_options(tsf-probe PRIVATE "$<$<CXX_COMPILER_ID:MSVC>:/utf-8>")

# ctest 冒烟：probe 自动拉起 server（继承本测试注入的环境变量）
file(MAKE_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/probe-user")
add_test(NAME tsf_probe COMMAND tsf-probe)
set_tests_properties(tsf_probe PROPERTIES
    ENVIRONMENT
    "TL_USER_DIR=${CMAKE_CURRENT_BINARY_DIR}/probe-user;TL_DATA_DIR=${CMAKE_SOURCE_DIR}/dict"
    TIMEOUT 60)
