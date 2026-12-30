/* No OS, no malloc, no stdio: Cortex-M3 startup and semihosted exit.
 * The only generated language code is the NIR->LLVM leaf under test.
 */
#include <stdint.h>
extern uint64_t nq_leaf(uint64_t, uint64_t);
extern unsigned __stack_top;
void test_reset(void);
__attribute__((section(".vectors"), used))
const uintptr_t vectors[] = {(uintptr_t)&__stack_top, (uintptr_t)test_reset};
static void semihost(unsigned op, const void *arg) {
    register unsigned r0 __asm__("r0")=op;
    register const void *r1 __asm__("r1")=arg;
    __asm__ volatile("bkpt 0xab" : "+r"(r0) : "r"(r1) : "memory");
}
void test_reset(void) {
    unsigned ok = nq_leaf(7,5)==46 && nq_leaf(2,9)==113;
    semihost(4,ok ? "NIR LLVM Cortex-M3 PASS\n":"NIR LLVM Cortex-M3 FAIL\n");
    unsigned exit_args[2]={0x20026,ok?0:1};
    semihost(0x20,exit_args);
    while(1) {}
}
