#ifndef COMMON_H
#define COMMON_H

#include <linux/types.h>
#include <net/if.h>

#define EEPROM_PAGE_LEN 128

struct module_eeprom {
    char ifname[IF_NAMESIZE];
    __u8 data[EEPROM_PAGE_LEN];
    
    __u8  i2c_address;
    __u8  page;
    __u32 offset;
    __u32 length;
};

#endif
