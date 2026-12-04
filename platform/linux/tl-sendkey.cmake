# tl-sendkey：开发期按键注入器（T-020a 排障引入）
# 用途：无 GUI 复现/验证引擎运行时行为——直连用户会话 ibus-daemon，
# 自建 InputContext 并 FocusIn + ProcessKeyEvent 注入键盘事件，
# 全链路覆盖 update_ui / update_lookup_table（2026-12-04 崩溃正是
# 只编译不运行的冒烟盲区）。
# 用法：IBUS_ADDRESS=... tl-sendkey 'wqvb\ '   （\ =转义空格）
add_executable(tl-sendkey tl-sendkey.c)
target_link_libraries(tl-sendkey PRIVATE ${IBUS_LIBRARIES})
target_include_directories(tl-sendkey PRIVATE ${IBUS_INCLUDE_DIRS})
if (CMAKE_CXX_FLAGS MATCHES "Wpedantic" OR CMAKE_C_FLAGS MATCHES "Wpedantic")
    target_compile_options(tl-sendkey PRIVATE -Wno-pedantic)
endif()
