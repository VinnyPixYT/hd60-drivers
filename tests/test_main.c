#include "test.h"

#define RUN(fn)                                \
    do {                                       \
        printf("  %s\n", #fn);                 \
        fn();                                  \
    } while (0)

int main(void)
{
    printf("hd60 host tests\n");
    RUN(test_sha256);
    RUN(test_protocol);
    RUN(test_firmware);
    RUN(test_input);
    RUN(test_device);
    RUN(test_session);
    RUN(test_writer);
    printf("all host tests passed\n");
    return 0;
}
