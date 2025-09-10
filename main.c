#include <stdio.h>
#include <stdlib.h>

#include "arguments.h"
#include "netlink.h"


static void print_eeprom_hex(struct module_eeprom *eeprom) {
    __u32 i, j, group_size = 16;

    for (i = 0; i < eeprom->length; i += group_size) {
        printf("0x%02x:\t", eeprom->offset + i);

        for (j = 0; j < group_size && i + j < eeprom->length; j++)
            printf(" %02x", eeprom->data[i + j]);

        putchar('\n');
    }
}

static void print_eeprom_raw(struct module_eeprom *eeprom) {
    fwrite(eeprom->data, 1, eeprom->length, stdout);
    putchar('\n');
}

static int get_eeprom_page(struct nl_sock_buff *nl, struct args *args) {
    int ret;
    
    ret = nl_get_eeprom_page(nl, &args->eeprom);
    if (ret == 0) {
        args->raw ? print_eeprom_raw(&args->eeprom):
            print_eeprom_hex(&args->eeprom);
    }

    return ret;
}

static int set_eeprom_page(struct nl_sock_buff *nl, struct args *args) {
    return nl_set_eeprom_page(nl, &args->eeprom);
}

int main(int argc, char *argv[]) {
    struct nl_sock_buff *nl;
    int ret = EXIT_FAILURE;
    struct args args;

    if (!check_args(argc, argv, &args))
        goto out;

    nl = nl_open_socket();
    if (!nl)
        goto out;

    ret = args.write ? set_eeprom_page(nl, &args) :
        get_eeprom_page(nl, &args);

    nl_close_socket(nl);

out:
    return ret ? EXIT_FAILURE : EXIT_SUCCESS;
}
