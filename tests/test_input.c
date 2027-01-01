#include "test.h"
#include "input.h"

static void test_table(void)
{
    CHECK(hd60_inputs_count == 4);
    CHECK(strcmp(hd60_inputs[0].name, "1080p") == 0);
    CHECK(strcmp(hd60_inputs[1].name, "720p60") == 0);
    CHECK(strcmp(hd60_inputs[2].name, "720p50") == 0);
    CHECK(strcmp(hd60_inputs[3].name, "576p50") == 0);
    CHECK(hd60_input_find("720p60") == &hd60_inputs[1]);
    CHECK(hd60_input_find("480p") == NULL);
}

static void test_modes_and_overrides(void)
{
    const hd60_input_format *native = hd60_input_find("1080p");
    const hd60_input_format *p720 = hd60_input_find("720p60");
    hd60_encoder_settings settings;
    static const struct {
        uint16_t reg;
        uint32_t value;
    } want[] = {
        {0xdd7b, 0xa6000500u},
        {0xd37b, 0xa60002d0u},
        {0xbd7b, 0xa6000671u},
        {0xb37b, 0xa10002eeu},
        {0xb17b, 0xa6000103u},
        {0xb77b, 0xa100001au},
        {0xab7b, 0xa6000500u},
        {0xa97b, 0xa10002d0u},
    };
    size_t i;
    const char *names[] = {"720p60", "720p50", "576p50"};

    CHECK(hd60_input_output_mode(native) == NULL);
    for (i = 0; i < 3; i++) {
        const hd60_input_format *in = hd60_input_find(names[i]);
        CHECK(in != NULL);
        CHECK(strcmp(hd60_input_output_mode(in), "720p60") == 0);
    }

    hd60_encoder_settings_init(&settings);
    CHECK(hd60_input_add_overrides(native, &settings) == 0);
    CHECK(settings.param_count == 0);

    hd60_encoder_settings_init(&settings);
    CHECK(hd60_input_add_overrides(p720, &settings) == 0);
    CHECK(settings.param_count == sizeof(want) / sizeof(want[0]));
    for (i = 0; i < settings.param_count; i++) {
        CHECK(settings.params[i].reg == want[i].reg);
        CHECK(settings.params[i].value == want[i].value);
    }
}

static void test_detect(void)
{
    CHECK(hd60_input_detect(0xb6d7, 0xba95) == hd60_input_find("1080p"));
    CHECK(hd60_input_detect(0xb05c, 0xba95) == hd60_input_find("720p60"));
    CHECK(hd60_input_detect(0xb05c, 0xbb74) == hd60_input_find("720p50"));
    CHECK(hd60_input_detect(0xb05c, 0xbb75) == hd60_input_find("720p50"));
    CHECK(hd60_input_detect(0xb0c3, 0xbb74) == hd60_input_find("576p50"));
    CHECK(hd60_input_detect((uint16_t)(0xb6d7 + 3), (uint16_t)(0xba95 - 2)) ==
          hd60_input_find("1080p"));

    CHECK(hd60_input_detect(0xb6d7, 0xad4d) == NULL);
    CHECK(hd60_input_detect(0x1234, 0xba95) == NULL);
    CHECK(hd60_input_detect(0xb0c3, 0xba95) == NULL);
}

void test_input(void)
{
    test_table();
    test_modes_and_overrides();
    test_detect();
}
