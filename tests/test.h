#ifndef HD60_TEST_H
#define HD60_TEST_H

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CHECK(cond)                                                          \
    do {                                                                     \
        if (!(cond)) {                                                       \
            fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);  \
            exit(1);                                                         \
        }                                                                    \
    } while (0)

#define CHECK_U64_EQ(got, want)                                              \
    do {                                                                     \
        unsigned long long g_ = (unsigned long long)(got);                   \
        unsigned long long w_ = (unsigned long long)(want);                  \
        if (g_ != w_) {                                                      \
            fprintf(stderr, "FAIL %s:%d: %s == %s (got %llu, want %llu)\n",  \
                    __FILE__, __LINE__, #got, #want, g_, w_);                \
            exit(1);                                                         \
        }                                                                    \
    } while (0)

void test_sha256(void);
void test_protocol(void);
void test_firmware(void);
void test_input(void);
void test_device(void);
void test_session(void);
void test_writer(void);

#endif
