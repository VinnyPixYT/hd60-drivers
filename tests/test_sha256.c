#include "test.h"
#include "sha256.h"

static void check_hex(const char *input, const char *want)
{
    hd60_sha256_ctx ctx;
    uint8_t digest[32];
    char hex[65];

    hd60_sha256_init(&ctx);
    hd60_sha256_update(&ctx, (const uint8_t *)input, strlen(input));
    hd60_sha256_final(&ctx, digest);
    hd60_sha256_hex(digest, hex);
    CHECK(strcmp(hex, want) == 0);
}

void test_sha256(void)
{
    check_hex("", "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855");
    check_hex("abc", "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad");
    check_hex("abcdbcdecdefdefgefghfghighijhijkijkljklmklmnlmnomnopnopq",
              "248d6a61d20638b8e5c026930c3e6039a33ce45964ff2167f6ecedd419db06c1");
}
