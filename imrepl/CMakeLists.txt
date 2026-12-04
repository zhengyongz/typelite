# imrepl —— 引擎终端驱动器
# 阶段 1 的主力开发界面：不接任何平台框架，在终端里敲编码、
# 看候选、验证全部输入逻辑。engine 的所有真实验证先在这里完成。
add_executable(imrepl main.cpp)
target_link_libraries(imrepl PRIVATE typelite)
