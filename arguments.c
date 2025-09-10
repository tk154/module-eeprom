#include "arguments.h"

#include <getopt.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define NUM_REQUIRED_ARGS 1

#define MAX_IF_NAMESIZE     (IF_NAMESIZE - 1)
#define MAX_I2C_ADDRESS     0x7F
#define MAX_PAGE            0xFF
#define MAX_OFFSET          0xFF
#define MAX_LENGTH          EEPROM_PAGE_LEN

#define DEFAULT_I2C_ADDRESS     0x50
#define DEFAULT_OFFSET_PAGE_0   0x00
#define DEFAULT_OFFSET_PAGE_N   0x80


struct cmd_args {
    char *ifname, *address, *data, *length, *offset, *page;
};

static __u32 eeprom_max_length(__u32 offset) {
    return MAX_LENGTH - (offset % DEFAULT_OFFSET_PAGE_N);
}

static bool print_usage(char *prog) {
    fprintf(stderr, "\nUsage: %s <iface> [options]\n\n", prog);

    fprintf(stderr, "Options:\n");
    fprintf(stderr, "  -a, --address    EEPROM I²C address (Default: 0x%hhx)\n", DEFAULT_I2C_ADDRESS);
    fprintf(stderr, "  -l, --length     EEPROM byte read length\n");
    fprintf(stderr, "  -o, --offset     EEPROM byte offset\n");
    fprintf(stderr, "  -p, --page       EEPROM page number\n");
    fprintf(stderr, "  -r, --raw        Raw mode, don't convert to hex\n");
    fprintf(stderr, "  -w, --write      Bytes to write to EEPROM\n\n");

    return false;
}

static bool __parse_number(char *str, const char *name, unsigned long *num,
                           unsigned long min, unsigned long max, bool hex) {
    unsigned long val;
    char *endptr;

    val = strtoul(str, &endptr, hex ? 16 : 10);

    if (!val && str == endptr) {
        fprintf(stderr, "%s '%s' couldn't be converted into a number.\n", name, str);
        return false;
    }
    if (val < min || val > max) {
        fprintf(stderr, hex ?
                "%s must be between 0x%x and 0x%x.\n" :
                "%s must be between %u and %u.\n",
                name, min, max);
        return false;
    }

    *num = val;
    return true;
}

static bool parse_number(char *str, const char *name, unsigned long *num,
                         unsigned long min, unsigned long max) {
    bool hex = !strncmp(str, "0x", 2);

    return __parse_number(str, name, num, min, max, hex);
}

static bool parse_i2c_address(char *str, __u8 *addr) {
    unsigned long val;

    if (!parse_number(str, "I²C address", &val, 0, MAX_I2C_ADDRESS))
        return false;

    *addr = val;
    return true;
}

static bool parse_page(char *str, __u8 *page) {
    unsigned long val;

    if (!parse_number(str, "page", &val, 0, MAX_PAGE))
        return false;

    *page = val;
    return true;
}

static bool parse_offset(char *str, __u32 *offset) {
    unsigned long val;

    if (!parse_number(str, "offset", &val, 0, MAX_OFFSET))
        return false;

    *offset = val;
    return true;
}

static bool parse_length(char *str, __u32 *length, __u32 offset) {
    __u32 max_length = eeprom_max_length(offset);
    unsigned long val;

    if (!parse_number(str, "length", &val, 1, max_length))
        return false;

    *length = val;
    return true;
}

static bool parse_hex_data(char *str, struct module_eeprom *eeprom, __u32 max_length) {
    const char *delim = " ";
    unsigned long byte;
    __u32 n_bytes = 0;
    char *tok;

    tok = strtok(str, delim);

    do {
        if (n_bytes == max_length) {
            fprintf(stderr, "Data length cannot be greater than %u.\n",
                max_length);
            return false;
        }

        if (!__parse_number(tok, "data byte", &byte, 0, 0xFF, true))
            return false;

        eeprom->data[n_bytes++] = byte;
        tok = strtok(NULL, delim);
    } while (tok);

    eeprom->length = n_bytes;

    return true;
}

static bool parse_raw_data(char *str, struct module_eeprom *eeprom, __u32 max_length) {
    size_t size = strlen(str);

    if (size > max_length) {
        fprintf(stderr, "Data length cannot be greater than %u.\n",
            max_length);
        return false;
    }

    memcpy(eeprom->data, str, size);
    eeprom->length = size;

    return true;
}

static bool parse_data(char *str, bool raw, struct module_eeprom *eeprom) {
    __u32 max_length = eeprom_max_length(eeprom->offset);

    return raw ? parse_raw_data(str, eeprom, max_length):
        parse_hex_data(str, eeprom, max_length);
}

static bool parse_ifname(char *str, char *ifname) {
    size_t size = strlen(str);

    if (size > MAX_IF_NAMESIZE) {
        fprintf(stderr, "Interface name length cannot be greater than %u.\n",
            MAX_IF_NAMESIZE);
        return false;
    }

    strcpy(ifname, str);
    return true;
}

static bool parse_cmd_args(int argc, char *argv[], struct args *args) {
    struct cmd_args c_args = {};
    int opt, opt_index;

    struct option options[] = {
        { "address", required_argument, 0, 'a' },
        { "length",  required_argument, 0, 'l' },
        { "offset",  required_argument, 0, 'o' },
        { "page",    required_argument, 0, 'p' },
        { "raw",     no_argument,       0, 'r' },
        { "write",   required_argument, 0, 'w' },
        { 0,         0,                 0,  0  }
    };

    while ((opt = getopt_long(argc, argv, "a:l:o:p:rw:", options, &opt_index)) != -1) {
        switch (opt) {
            case 'a': c_args.address = optarg; break;
            case 'l': c_args.length = optarg; break;
            case 'o': c_args.offset = optarg; break;
            case 'p': c_args.page = optarg; break;
            case 'r': args->raw = true; break;
            case 'w': args->write = true; c_args.data = optarg; break;
            case '?': return false;
        }
    }

    if (argc - optind != NUM_REQUIRED_ARGS)
        return false;

    c_args.ifname = argv[optind];

    if (!c_args.page) {
        fputs("Missing page argument.\n", stderr);
        return false;
    }

    if (args->write && c_args.length) {
        fputs("Arguments length and write cannot be specified together.\n", stderr);
        return false;
    }

    if (!parse_ifname(c_args.ifname, args->eeprom.ifname))
        return false;

    if (!parse_page(c_args.page, &args->eeprom.page))
        return false;

    if (c_args.address && !parse_i2c_address(c_args.address, &args->eeprom.i2c_address))
        return false;

    if (c_args.offset && !parse_offset(c_args.offset, &args->eeprom.offset))
        return false;

    if (c_args.length && !parse_length(c_args.length, &args->eeprom.length, args->eeprom.offset))
        return false;

    if (args->write && !parse_data(c_args.data, args->raw, &args->eeprom))
        return false;

    return true;
}

bool check_args(int argc, char* argv[], struct args *args) {
    memset(args, 0, sizeof(*args));

    if (!parse_cmd_args(argc, argv, args)) {
        print_usage(argv[0]);
        return false;
    }

    if (!args->eeprom.i2c_address)
        args->eeprom.i2c_address = DEFAULT_I2C_ADDRESS;

    if (!args->eeprom.offset)
        args->eeprom.offset = args->eeprom.page ? DEFAULT_OFFSET_PAGE_N : DEFAULT_OFFSET_PAGE_0;

    if (!args->eeprom.length)
        args->eeprom.length = eeprom_max_length(args->eeprom.offset);

    return true;
}
