#include "tlib.h"

int tlib_fail, tlib_checks;
void test_conv_all(void);
void test_cli_all(void);
void test_can_all(void);

int main(void)
{
    test_conv_all();
    test_cli_all();
    test_can_all();
    printf("\n%d checks, %d failed\n", tlib_checks, tlib_fail);
    return tlib_fail ? 1 : 0;
}
