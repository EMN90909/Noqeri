#include <stdint.h>
#include <stdio.h>

typedef struct CallbackFrame {
    int32_t status;
    int64_t value;
} CallbackFrame;

extern int32_t noqeri_test_callback(void *frame, int32_t add);

int main(void) {
    CallbackFrame frame = { .status = 7, .value = 40 };
    if (noqeri_test_callback(&frame, 2) != 7) return 1;
    if (frame.value != 42) return 2;
    puts("PORTABLE_C_CALLBACK_ABI_PASS");
    return 0;
}
