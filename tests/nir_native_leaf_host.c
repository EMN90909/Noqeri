#include <stdint.h>
#include <stdio.h>
#include <inttypes.h>
extern uint64_t nq_leaf(uint64_t, uint64_t);
int main(void) {
    uint64_t a=nq_leaf(7,5), b=nq_leaf(2,9);
    printf("%" PRIu64 "\n%" PRIu64 "\n",a,b);
    return (a==46 && b==113) ? 0 : 1;
}
