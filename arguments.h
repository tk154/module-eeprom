#ifndef ARGUMENTS_H
#define ARGUMENTS_H

#include <stdbool.h>
#include "common.h"

struct args {
    struct module_eeprom eeprom;

    bool write;
    bool raw;
};

bool check_args(int argc, char *argv[], struct args *args);

#endif
