#ifndef NETLINK_H
#define NETLINK_H

#include "common.h"

struct nl_sock_buff;

struct nl_sock_buff *nl_open_socket();
void nl_close_socket(struct nl_sock_buff *nl);

int nl_get_eeprom_page(struct nl_sock_buff *nl, struct module_eeprom *eeprom);
int nl_set_eeprom_page(struct nl_sock_buff *nl, struct module_eeprom *eeprom);

#endif
