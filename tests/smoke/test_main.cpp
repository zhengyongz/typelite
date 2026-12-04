/*
 * test_main.cpp —— 极简零依赖测试入口
 * 每个 test_*.cpp 提供 int run_xxx_tests()（返回失败用例数），
 * 在本文件注册。汇总出口与 DocLite 台账同款口径：全过或数失败数。
 */
#include <cstdio>

/* 各测试文件提供的入口 */
extern int run_engine_stub_tests(void);
extern int run_mixer_tests(void);
extern int run_user_tests(void);

int main(void)
{
    int fail = 0;

    fail += run_engine_stub_tests();
    fail += run_mixer_tests();
    fail += run_user_tests();

    puts("----------------------------------------");
    printf("冒烟测试: %s（%d 项失败）\n", fail == 0 ? "全部通过 ✅" : "存在失败 ❌", fail);
    return fail == 0 ? 0 : 1;
}
