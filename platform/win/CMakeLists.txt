# Windows 接入层（阶段 3，D-021 架构：TSF DLL + server + 命名管道 IPC）
#
#   typelite-server —— 引擎宿主进程（T-030a）
#   tsf-probe      —— IPC 探针（T-030a；ctest 断言冒烟，自动拉起/关停
#                     server，即 server + IPC + 引擎端到端无头验证）
#   typelite-tsf   —— TSF 文本服务 DLL（T-030b/c 后续加入）
#   install/uninstall.bat + README-win.md —— 用户级安装包（T-030d）
#
# 零第三方依赖：仅 Windows SDK。CI windows-latest 的 build job 会自动
# 构建并经 ctest 跑 tsf_probe 冒烟。

# MSVC 静态链接 CRT：产物零运行库依赖（Win10 老机免装 VC redist；
# llvm-mingw 默认已静态，此变量对 MSVC 生效）
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")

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

# ================= T-030b：TSF 文本服务 DLL =================
# COM in-proc server：全按键/渲染逻辑走 IPC，不链引擎（D-021）。
# uuid.lib 提供系统 GUID（IID_*/CLSID_TF_*/GUID_TFCAT_*）实例；
# 自定义 GUID 实例化在 tsf/guids-instance.cpp（唯一 initguid TU）。
add_library(typelite-tsf SHARED
    tsf/guids-instance.cpp
    tsf/tsf-main.cpp
    tsf/tsf-composition.cpp
    tsf/tsf-register.cpp
    tsf/ipc-client.cpp
    tsf/keys.cpp
    tsf/candwin.cpp
    tsf/exports.def)
target_include_directories(typelite-tsf PRIVATE ${PROJECT_SOURCE_DIR}/engine/include)
target_link_libraries(typelite-tsf PRIVATE ole32 advapi32 uuid user32 gdi32)
target_compile_options(typelite-tsf PRIVATE "$<$<CXX_COMPILER_ID:MSVC>:/utf-8>")
# 产物名跨工具链统一为 typelite-tsf.dll（mingw 默认加 lib 前缀）
set_target_properties(typelite-tsf PROPERTIES PREFIX "")

# 注册冒烟工具：LoadLibrary DLL → DllRegisterServer → 断言 HKCU
# 注册表 → DllUnregisterServer → 断言清理（CI 无头可跑）
add_executable(tl-tsf-register-check tsf-register-check.cpp)
target_compile_options(tl-tsf-register-check PRIVATE "$<$<CXX_COMPILER_ID:MSVC>:/utf-8>")
add_test(NAME tsf_register_check COMMAND tl-tsf-register-check)
set_tests_properties(tsf_register_check PROPERTIES TIMEOUT 60)

# ================= T-030d：分发布局（cmake --install → zip） =================
# 产物即用户级安装包：根目录 exe/dll/bat/README + dict/。
install(TARGETS typelite-server tsf-probe tl-tsf-register-check typelite-tsf
        RUNTIME DESTINATION .
        LIBRARY DESTINATION .
        ARCHIVE DESTINATION .)
install(DIRECTORY ${CMAKE_SOURCE_DIR}/dict/ DESTINATION dict
        FILES_MATCHING PATTERN "*.tsv" PATTERN "*.txt")
install(FILES install.bat uninstall.bat README-win.md DESTINATION .)
