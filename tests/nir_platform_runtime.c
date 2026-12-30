/* Minimal ABI harness for the NIR LLVM emitter qualification fixture.
 * It deliberately implements exactly the declared LLVM runtime signatures,
 * including integer-encoded pointers on 32-bit and 64-bit hosts.
 */
#include <stdint.h>
#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
int64_t nq_rt_arena_alloc(int64_t bytes) {
    if (bytes < 0 || (uint64_t)bytes > SIZE_MAX) abort();
    void *p = calloc(1, (size_t)bytes ? (size_t)bytes : 1);
    if (!p) abort();
    return (int64_t)(uintptr_t)p;
}
void nq_rt_print_i64(int64_t n) { printf("%" PRId64 "\n", n); }
void nq_rt_bounds_trap(void) { abort(); }
extern int64_t noqeri_entry(void);
int main(void) { return (int)noqeri_entry(); }
