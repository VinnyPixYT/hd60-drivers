#include "device.h"
#include "firmware.h"
#include "input.h"
#include "platform.h"
#include "protocol.h"
#include "session.h"
#include "usb_libusb.h"

#include <errno.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifndef PATH_MAX
#define PATH_MAX 4096
#endif

#define HD60_VERSION "0.1.0"

static void usage(FILE *out)
{
    fprintf(out,
            "hd60 " HD60_VERSION " - driver for the original Elgato Game Capture HD60 (0fd9:005c)\n"
            "\n"
            "Usage:\n"
            "  hd60 detect\n"
            "      Find the card, print its USB speed, interface and endpoints, and whether\n"
            "      the bridge firmware is already running. Read-only; uploads nothing.\n"
            "\n"
            "  hd60 firmware extract <BeddoLibrary.dylib|image|-> [-o <hd60-bridge.bin>]\n"
            "      Validate/extract the HD60 bridge firmware. Default output:\n"
            "      Linux: $XDG_DATA_HOME/hd60/hd60-bridge.bin (or ~/.local/share/...);\n"
            "      Windows: %%LOCALAPPDATA%%\\hd60\\hd60-bridge.bin.\n"
            "\n"
            "  hd60 capture [options]\n"
            "      Boot the card if needed, configure it, record its raw MPEG-TS stream to a\n"
            "      file, and shut it down cleanly on Ctrl+C.\n"
            "\n"
            "Capture options:\n"
            "  --firmware <path>   Firmware image (default: platform user-data path;\n"
            "                      see `firmware extract` above)\n"
            "  -o, --output <file> Output .ts file (required)\n"
            "  --input <name>      auto (default), 1080p, 720p60, 720p50, or 576p50\n"
            "  --bitrate <kbps>    Average bitrate 1-40000 (default: Elgato's recorded value)\n"
            "  --param REG=VALUE   Advanced: override an encoder parameter (hex register),\n"
            "                      repeatable; bad values can stop the encoder until replug\n"
            "  -v, --verbose       Print progress\n"
            "\n"
            "Source setup for this milestone's hardware test: HDMI 720p60 at 60 Hz.\n");
}

static uint8_t *read_all(FILE *file, size_t *out_len, int *io_error)
{
    size_t capacity = 65536;
    size_t len = 0;
    uint8_t *buf = malloc(capacity);

    *io_error = 0;
    if (buf == NULL) {
        *io_error = 1;
        errno = ENOMEM;
        return NULL;
    }
    for (;;) {
        size_t n;
        if (len == capacity) {
            size_t new_capacity = capacity * 2;
            uint8_t *grown = realloc(buf, new_capacity);
            if (grown == NULL) {
                free(buf);
                *io_error = 1;
                errno = ENOMEM;
                return NULL;
            }
            buf = grown;
            capacity = new_capacity;
        }
        n = fread(buf + len, 1, capacity - len, file);
        len += n;
        if (n == 0) {
            if (ferror(file)) {
                free(buf);
                *io_error = 1;
                return NULL;
            }
            break;
        }
    }
    *out_len = len;
    return buf;
}

static uint8_t *read_file(const char *path, size_t *out_len, int *io_error)
{
    FILE *file;
    uint8_t *data;

    *io_error = 0;
    if (strcmp(path, "-") == 0) {
        platform_set_binary_stdin();
        return read_all(stdin, out_len, io_error);
    }
    file = fopen(path, "rb");
    if (file == NULL) {
        *io_error = 1;
        return NULL;
    }
    data = read_all(file, out_len, io_error);
    if (fclose(file) != 0 && !*io_error) {
        free(data);
        *io_error = 1;
        return NULL;
    }
    return data;
}

static int write_file(const char *path, const uint8_t *data, size_t len)
{
    FILE *file;
    int ok = 1;

    if (strcmp(path, "-") == 0) {
        platform_set_binary_stdout();
        if (fwrite(data, 1, len, stdout) != len || fflush(stdout) != 0) {
            return -1;
        }
        return 0;
    }
    if (platform_make_parent_dirs(path) != 0) {
        fprintf(stderr, "hd60: cannot create parent directory for %s: %s\n",
                path, strerror(errno));
        return -1;
    }
    file = fopen(path, "wb");
    if (file == NULL) {
        fprintf(stderr, "hd60: cannot create %s: %s\n", path, strerror(errno));
        return -1;
    }
    if (fwrite(data, 1, len, file) != len || fflush(file) != 0) {
        ok = 0;
    }
    if (fclose(file) != 0) {
        ok = 0;
    }
    if (!ok) {
        fprintf(stderr, "hd60: failed writing %s\n", path);
        (void)remove(path);
        return -1;
    }
    return 0;
}

static int cmd_firmware_extract(int argc, char **argv)
{
    const char *source = NULL;
    const char *dest = NULL;
    char default_dest[PATH_MAX];
    uint8_t *input = NULL;
    size_t input_len = 0;
    uint8_t *wire = NULL;
    size_t wire_len = 0;
    uint8_t *extracted = NULL;
    size_t extracted_len = 0;
    hd60_firmware fw;
    hd60_fw_error_info fwerr;
    char msg[320];
    int io_error = 0;
    int i;
    FILE *status_out = stdout;

    for (i = 0; i < argc; i++) {
        if (strcmp(argv[i], "-o") == 0 || strcmp(argv[i], "--output") == 0) {
            if (i + 1 >= argc) {
                fprintf(stderr, "hd60: %s needs a path\n", argv[i]);
                return 2;
            }
            dest = argv[++i];
        } else if (argv[i][0] == '-' && strcmp(argv[i], "-") != 0) {
            fprintf(stderr, "hd60: unknown firmware extract option: %s\n", argv[i]);
            return 2;
        } else if (source == NULL) {
            source = argv[i];
        } else {
            fprintf(stderr, "hd60: unexpected argument: %s\n", argv[i]);
            return 2;
        }
    }
    if (source == NULL) {
        fprintf(stderr, "hd60: firmware extract needs a BeddoLibrary.dylib or image\n");
        usage(stderr);
        return 2;
    }
    if (dest == NULL) {
        if (platform_default_firmware_path(default_dest, sizeof(default_dest)) != 0) {
            fprintf(stderr,
                    "hd60: cannot determine default firmware path; pass -o <file>\n");
            return 1;
        }
        dest = default_dest;
    }

    input = read_file(source, &input_len, &io_error);
    if (input == NULL) {
        fprintf(stderr, "hd60: cannot read %s: %s\n", source,
                strerror(io_error ? errno : EIO));
        return 1;
    }

    if (hd60_firmware_parse(input, input_len, &fw, &fwerr) == 0) {
        wire = input;
        wire_len = input_len;
        input = NULL;
    } else {
        if (hd60_firmware_extract_library(input, input_len, &extracted,
                                          &extracted_len, &fwerr) != 0) {
            hd60_fw_error_message(&fwerr, msg, sizeof(msg));
            fprintf(stderr, "hd60: %s\n", msg);
            free(input);
            return 1;
        }
        if (hd60_firmware_parse(extracted, extracted_len, &fw, &fwerr) != 0) {
            hd60_fw_error_message(&fwerr, msg, sizeof(msg));
            fprintf(stderr, "hd60: %s\n", msg);
            free(extracted);
            free(input);
            return 1;
        }
        wire = extracted;
        free(input);
        input = NULL;
    }

    if (strcmp(dest, "-") == 0) {
        status_out = stderr;
    }
    if (write_file(dest, wire, wire_len) != 0) {
        free(wire);
        hd60_firmware_free(&fw);
        return 1;
    }
    if (hd60_firmware_is_tested(&fw)) {
        fprintf(status_out, "extracted %s (%zu records, tested image)\n",
                dest, fw.count);
    } else {
        fprintf(status_out,
                "extracted %s (%zu records, NOT the tested image; sha256 %s)\n",
                dest, fw.count, fw.sha256);
    }
    free(wire);
    hd60_firmware_free(&fw);
    return 0;
}

static int parse_bitrate(const char *text, uint32_t *out)
{
    char *end = NULL;
    unsigned long value;

    if (text == NULL || *text == '\0' || *text == '-') {
        return 0;
    }
    errno = 0;
    value = strtoul(text, &end, 10);
    if (errno != 0 || end == text || *end != '\0' ||
        value < 1 || value > HD60_MAX_BITRATE_KBPS) {
        return 0;
    }
    *out = (uint32_t)value;
    return 1;
}

typedef struct {
    FILE *file;
    uint64_t bytes;
    int error;
} file_sink;

static int file_sink_write(void *ctx, const uint8_t *data, size_t len)
{
    file_sink *sink = ctx;

    if (sink->error) {
        return 1;
    }
    if (fwrite(data, 1, len, sink->file) != len || fflush(sink->file) != 0) {
        sink->error = 1;
        return 1;
    }
    sink->bytes += (uint64_t)len;
    return 0;
}

static int cmd_capture(int argc, char **argv)
{
    const char *firmware_path = NULL;
    const char *output_path = NULL;
    const char *input_name = "auto";
    int has_bitrate = 0;
    uint32_t bitrate_kbps = 0;
    int verbose = 0;
    hd60_encoder_settings extra;
    hd60_firmware firmware;
    hd60_fw_error_info fwerr;
    hd60_libusb usb;
    hd60_device_error dev_err;
    hd60_device device;
    hd60_transport transport;
    hd60_libusb_stream *stream = NULL;
    hd60_ts_source source;
    hd60_session_config cfg;
    hd60_session_result result;
    const hd60_input_format *input;
    volatile sig_atomic_t stop = 0;
    file_sink sink;
    FILE *out = NULL;
    char default_fw[PATH_MAX];
    char msg[320];
    int rc;
    int exit_code = 1;
    int i;

    hd60_encoder_settings_init(&extra);
    for (i = 0; i < argc; i++) {
        if (strcmp(argv[i], "--help") == 0 || strcmp(argv[i], "-h") == 0) {
            usage(stdout);
            return 0;
        } else if (strcmp(argv[i], "--firmware") == 0) {
            if (i + 1 >= argc) {
                fprintf(stderr, "hd60: --firmware needs a path\n");
                return 2;
            }
            firmware_path = argv[++i];
        } else if (strcmp(argv[i], "-o") == 0 || strcmp(argv[i], "--output") == 0) {
            if (i + 1 >= argc) {
                fprintf(stderr, "hd60: %s needs a path\n", argv[i]);
                return 2;
            }
            output_path = argv[++i];
        } else if (strcmp(argv[i], "--input") == 0) {
            if (i + 1 >= argc) {
                fprintf(stderr, "hd60: --input needs a value\n");
                return 2;
            }
            input_name = argv[++i];
        } else if (strcmp(argv[i], "--bitrate") == 0) {
            if (i + 1 >= argc) {
                fprintf(stderr, "hd60: --bitrate needs a value\n");
                return 2;
            }
            if (!parse_bitrate(argv[++i], &bitrate_kbps)) {
                fprintf(stderr,
                        "hd60: --bitrate must be an integer from 1 to %u kbit/s\n",
                        HD60_MAX_BITRATE_KBPS);
                return 2;
            }
            has_bitrate = 1;
        } else if (strcmp(argv[i], "--param") == 0) {
            const char *param;
            uint16_t reg;
            uint32_t value;
            if (i + 1 >= argc) {
                fprintf(stderr, "hd60: --param needs REG=VALUE\n");
                return 2;
            }
            param = argv[++i];
            if (!hd60_parse_param(param, &reg, &value)) {
                fprintf(stderr, "hd60: invalid --param '%s' (expected REG=VALUE)\n",
                        param);
                return 2;
            }
            if (hd60_encoder_settings_add_param(&extra, reg, value) != 0) {
                fprintf(stderr, "hd60: too many --param overrides\n");
                return 2;
            }
        } else if (strcmp(argv[i], "-v") == 0 || strcmp(argv[i], "--verbose") == 0) {
            verbose = 1;
        } else {
            fprintf(stderr, "hd60: unknown capture option: %s\n", argv[i]);
            return 2;
        }
    }
    if (output_path == NULL) {
        fprintf(stderr, "hd60: capture needs -o <out.ts>\n");
        return 2;
    }
    if (strcmp(output_path, "-") == 0) {
        fprintf(stderr, "hd60: capture requires a file path for -o (not stdout)\n");
        return 2;
    }
    if (strcmp(input_name, "auto") != 0) {
        input = hd60_input_find(input_name);
        if (input == NULL) {
            fprintf(stderr,
                    "hd60: unknown input '%s' (use auto, 1080p, 720p60, 720p50 or 576p50)\n",
                    input_name);
            return 2;
        }
    } else {
        input = &hd60_inputs[0];
    }
    if (firmware_path == NULL) {
        if (platform_default_firmware_path(default_fw, sizeof(default_fw)) != 0) {
            fprintf(stderr, "hd60: cannot determine default firmware path; pass --firmware\n");
            return 1;
        }
        firmware_path = default_fw;
    }
    if (hd60_firmware_load(firmware_path, &firmware, &fwerr) != 0) {
        hd60_fw_error_message(&fwerr, msg, sizeof(msg));
        fprintf(stderr, "hd60: %s\n", msg);
        return 1;
    }
    if (!hd60_firmware_is_tested(&firmware)) {
        fprintf(stderr,
                "hd60: warning: firmware %s is NOT the tested image (sha256 %s, expected %s); continuing\n",
                firmware_path, firmware.sha256, HD60_TESTED_FIRMWARE_SHA256);
    }
    out = fopen(output_path, "wb");
    if (out == NULL) {
        fprintf(stderr, "hd60: cannot create %s: %s\n", output_path, strerror(errno));
        hd60_firmware_free(&firmware);
        return 1;
    }
    memset(&sink, 0, sizeof(sink));
    sink.file = out;

    if (platform_install_stop_handlers(&stop) != 0) {
        fprintf(stderr, "hd60: cannot install signal handlers: %s\n", strerror(errno));
        goto cleanup;
    }
    if (hd60_libusb_open(&usb, &dev_err) != 0) {
        hd60_device_error_text(&dev_err, msg, sizeof(msg));
        fprintf(stderr, "hd60: %s\n", msg);
        goto cleanup;
    }
    hd60_libusb_transport(&usb, &transport);
    hd60_device_init(&device, transport);
    stream = hd60_libusb_stream_new(&usb);
    if (stream == NULL) {
        fprintf(stderr, "hd60: out of memory allocating USB stream transfers\n");
        hd60_libusb_close(&usb);
        goto cleanup;
    }
    hd60_libusb_stream_source(stream, &source);

    memset(&cfg, 0, sizeof(cfg));
    cfg.firmware = &firmware;
    cfg.input = input;
    cfg.auto_input = strcmp(input_name, "auto") == 0;
    cfg.has_bitrate = has_bitrate;
    cfg.bitrate_kbps = bitrate_kbps;
    cfg.extra_params = extra.params;
    cfg.extra_param_count = extra.param_count;
    cfg.verbose = verbose;

    rc = hd60_session_run(&device, &source, &cfg, file_sink_write, &sink, &stop,
                          &result, &dev_err);
    if (rc != 0) {
        hd60_device_error_text(&dev_err, msg, sizeof(msg));
        fprintf(stderr, "hd60: %s\n", msg);
    } else {
        exit_code = sink.error ? 1 : 0;
        if (sink.error) {
            fprintf(stderr, "hd60: writing %s failed\n", output_path);
        } else {
            fprintf(stderr, "hd60: stopped after %llu bytes written to %s\n",
                    (unsigned long long)sink.bytes, output_path);
        }
    }
    hd60_libusb_stream_free(stream);
    stream = NULL;
    hd60_libusb_close(&usb);

cleanup:
    if (out != NULL) {
        if (fclose(out) != 0 && exit_code == 0) {
            fprintf(stderr, "hd60: failed closing %s: %s\n", output_path, strerror(errno));
            exit_code = 1;
        }
    }
    hd60_firmware_free(&firmware);
    return exit_code;
}

int main(int argc, char **argv)
{
    if (argc < 2) {
        usage(stderr);
        return 2;
    }
    if (strcmp(argv[1], "--help") == 0 || strcmp(argv[1], "-h") == 0 ||
        strcmp(argv[1], "help") == 0) {
        usage(stdout);
        return 0;
    }
    if (strcmp(argv[1], "--version") == 0 || strcmp(argv[1], "version") == 0) {
        printf("hd60 " HD60_VERSION "\n");
        return 0;
    }
    if (strcmp(argv[1], "detect") == 0) {
        if (argc != 2) {
            fprintf(stderr, "hd60: detect takes no arguments\n");
            return 2;
        }
        return hd60_usb_detect_report();
    }
    if (strcmp(argv[1], "firmware") == 0) {
        if (argc >= 3 && strcmp(argv[2], "extract") == 0) {
            return cmd_firmware_extract(argc - 3, argv + 3);
        }
        fprintf(stderr, "hd60: usage: hd60 firmware extract <file> [-o <bin>]\n");
        return 2;
    }
    if (strcmp(argv[1], "capture") == 0) {
        return cmd_capture(argc - 2, argv + 2);
    }
    fprintf(stderr, "hd60: unknown command: %s\n", argv[1]);
    usage(stderr);
    return 2;
}
