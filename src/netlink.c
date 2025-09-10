#include "netlink.h"

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include <linux/ethtool.h>
#include <linux/ethtool_netlink.h>

#include <linux/genetlink.h>
#include <linux/netlink.h>

#include <libmnl/libmnl.h>

//#define ETHTOOL_MSG_MODULE_EEPROM_SET 44  // For Linux Kernel v6.6
#define ETHTOOL_MSG_MODULE_EEPROM_SET 46    // For Linux Kernel v6.12

#define DECLARE_ATTR_TB_INFO(tbl) \
	struct attr_tb_info tbl ## _info = { (tbl), (MNL_ARRAY_SIZE(tbl) - 1) }


struct nl_sock_buff {
    struct mnl_socket *sock;
    unsigned int seq, port_id;

    void *buff;
    size_t buff_size;
};

struct attr_tb_info {
	const struct nlattr **tb;
	unsigned int max_type;
};

static struct nlmsghdr *init_msg(void *buffer, int family, int cmd, unsigned int flags, int version) {
    struct genlmsghdr *genlhdr;
	struct nlmsghdr *nlhdr;

    nlhdr = mnl_nlmsg_put_header(buffer);
    nlhdr->nlmsg_type = family;
    nlhdr->nlmsg_flags = flags;

    genlhdr = mnl_nlmsg_put_extra_header(nlhdr, sizeof(*genlhdr));
    genlhdr->cmd = cmd;
    genlhdr->version = version;

    return nlhdr;
}

static int send_msg(struct nl_sock_buff *nl) {
    struct nlmsghdr *nlhdr = nl->buff;

    if (mnl_socket_sendto(nl->sock, nlhdr, nlhdr->nlmsg_len) < 0) {
        perror("mnl_socket_sendto");
        return -errno;
    }

    return 0;
}

static int attr_cb(const struct nlattr *attr, void *data) {
	const struct attr_tb_info *tb_info = data;
	uint16_t type = mnl_attr_get_type(attr);

	if (type <= tb_info->max_type)
		tb_info->tb[type] = attr;

	return MNL_CB_OK;
}


static int process_ack(struct nlmsghdr *nlhdr, unsigned long len) {
	const struct nlattr *tb[NLMSGERR_ATTR_MAX + 1] = {};
    DECLARE_ATTR_TB_INFO(tb);
	unsigned int err_offset = 0;
	unsigned int tlv_offset;
	struct nlmsgerr *nlerr;

	if ((len < NLMSG_HDRLEN + sizeof(*nlerr)) || (len < nlhdr->nlmsg_len))
		return -EFAULT;

	nlerr = mnl_nlmsg_get_payload(nlhdr);
	if (!(nlhdr->nlmsg_flags & NLM_F_ACK_TLVS))
		goto tlv_done;

	tlv_offset = sizeof(*nlerr);
	if (!(nlhdr->nlmsg_flags & NLM_F_CAPPED))
		tlv_offset += MNL_ALIGN(mnl_nlmsg_get_payload_len(&nlerr->msg));

	if (mnl_attr_parse(nlhdr, tlv_offset, attr_cb, &tb_info) < 0)
		goto tlv_done;

	if (tb[NLMSGERR_ATTR_MSG]) {
		const char *msg = mnl_attr_get_str(tb[NLMSGERR_ATTR_MSG]);

		fprintf(stderr, "netlink %s: %s",
			nlerr->error ? "error" : "warning", msg);
		if (tb[NLMSGERR_ATTR_OFFS])
			fprintf(stderr, " (offset %u)",
				mnl_attr_get_u32(tb[NLMSGERR_ATTR_OFFS]));
		fputc('\n', stderr);
	}
	if (tb[NLMSGERR_ATTR_OFFS])
		err_offset = mnl_attr_get_u32(tb[NLMSGERR_ATTR_OFFS]);

tlv_done:
	if (nlerr->error) {
		errno = -nlerr->error;
		perror("netlink error");
	}

	return nlerr->error;
}

static int process_reply(struct nl_sock_buff *nl, mnl_cb_t reply_cb, void *data) {
    struct nlmsghdr *nlhdr;
    ssize_t len;
    int ret;

    do {
        len = mnl_socket_recvfrom(nl->sock, nl->buff, nl->buff_size);
        if (len < 0) {
            perror("mnl_socket_recvfrom");
            return -errno;
        }
        if (!len)
            return 0;
        if (len < NLMSG_HDRLEN)
            return -EFAULT;

        nlhdr = (struct nlmsghdr*)nl->buff;
        if (nlhdr->nlmsg_type == NLMSG_ERROR)
            return process_ack(nlhdr, len);

        ret = mnl_cb_run(nl->buff, len, nl->seq, nl->port_id, reply_cb, data);
    } while (ret > 0);

    return ret;
}


static int get_genl_family_cb(const struct nlmsghdr *nlhdr, void *data) {
	const struct nlattr *tb[CTRL_ATTR_MAX + 1] = {};
	DECLARE_ATTR_TB_INFO(tb);
	__u16 *ethnl_fam = data;
    int ret;

	ret = mnl_attr_parse(nlhdr, GENL_HDRLEN, attr_cb, &tb_info);
	if (ret < 0)
		return ret;

    if (!tb[CTRL_ATTR_FAMILY_ID]) {
        fputs("netlink didn't return ethtool family ID\n", stderr);
        return MNL_CB_ERROR;
    }

    *ethnl_fam = mnl_attr_get_u16(tb[CTRL_ATTR_FAMILY_ID]);

	return MNL_CB_OK;
}

static int get_eeprom_page_reply_cb(const struct nlmsghdr *nlhdr, void *data) {
	const struct nlattr *tb[ETHTOOL_A_MODULE_EEPROM_MAX + 1] = {};
    struct module_eeprom *eeprom = data;
	DECLARE_ATTR_TB_INFO(tb);
    void *eeprom_data;
	int ret;

	ret = mnl_attr_parse(nlhdr, GENL_HDRLEN, attr_cb, &tb_info);
	if (ret < 0)
		return ret;

	if (!tb[ETHTOOL_A_MODULE_EEPROM_DATA]) {
        fputs("netlink didn't return module EEPROM data\n", stderr);
        return MNL_CB_ERROR;
    }

	eeprom_data = mnl_attr_get_payload(tb[ETHTOOL_A_MODULE_EEPROM_DATA]);
    memcpy(eeprom->data, eeprom_data, eeprom->length);

	return MNL_CB_OK;
}


static int get_genl_family(struct nl_sock_buff *nl) {
    struct nlmsghdr *nlhdr;
    __u16 ethnl_family = 0;
    int ret;

    nlhdr = init_msg(nl->buff, GENL_ID_CTRL, CTRL_CMD_GETFAMILY,
                        NLM_F_REQUEST | NLM_F_ACK, 1);
    mnl_attr_put_strz(nlhdr, CTRL_ATTR_FAMILY_NAME, ETHTOOL_GENL_NAME);

    ret = send_msg(nl);
    if (ret < 0)
        return ret;

    ret = process_reply(nl, get_genl_family_cb, &ethnl_family);
    return ret < 0 ? ret : ethnl_family;
}

int nl_get_eeprom_page(struct nl_sock_buff *nl, struct module_eeprom *eeprom) {
    struct nlmsghdr *nlhdr;
    struct nlattr *nest;
    __u16 ethnl_family;
    int ret;

    ethnl_family = get_genl_family(nl);
    if (ethnl_family <= 0)
        return -ENOENT;
    
    nlhdr = init_msg(nl->buff, ethnl_family, ETHTOOL_MSG_MODULE_EEPROM_GET,
                        NLM_F_REQUEST | NLM_F_ACK, ETHTOOL_GENL_VERSION);

    nest = mnl_attr_nest_start(nlhdr, ETHTOOL_A_MODULE_EEPROM_HEADER);
    mnl_attr_put_strz(nlhdr, ETHTOOL_A_HEADER_DEV_NAME, eeprom->ifname);
    mnl_attr_nest_end(nlhdr, nest);

    mnl_attr_put_u8(nlhdr, ETHTOOL_A_MODULE_EEPROM_I2C_ADDRESS, eeprom->i2c_address);
    mnl_attr_put_u8(nlhdr, ETHTOOL_A_MODULE_EEPROM_PAGE, eeprom->page);
    mnl_attr_put_u32(nlhdr, ETHTOOL_A_MODULE_EEPROM_OFFSET, eeprom->offset);
    mnl_attr_put_u32(nlhdr, ETHTOOL_A_MODULE_EEPROM_LENGTH, eeprom->length);

    ret = send_msg(nl);
    if (ret < 0)
        return ret;

    return process_reply(nl, get_eeprom_page_reply_cb, eeprom);
}

int nl_set_eeprom_page(struct nl_sock_buff *nl, struct module_eeprom *eeprom) {
    struct nlmsghdr *nlhdr;
    struct nlattr *nest;
    __u16 ethnl_family;
    int ret;

    ethnl_family = get_genl_family(nl);
    if (ethnl_family <= 0)
        return -ENOENT;
    
    nlhdr = init_msg(nl->buff, ethnl_family, ETHTOOL_MSG_MODULE_EEPROM_SET,
                        NLM_F_REQUEST | NLM_F_ACK, ETHTOOL_GENL_VERSION);

    nest = mnl_attr_nest_start(nlhdr, ETHTOOL_A_MODULE_EEPROM_HEADER);
    mnl_attr_put_strz(nlhdr, ETHTOOL_A_HEADER_DEV_NAME, eeprom->ifname);
    mnl_attr_nest_end(nlhdr, nest);

    mnl_attr_put_u8(nlhdr, ETHTOOL_A_MODULE_EEPROM_I2C_ADDRESS, eeprom->i2c_address);
    mnl_attr_put_u8(nlhdr, ETHTOOL_A_MODULE_EEPROM_PAGE, eeprom->page);
    mnl_attr_put_u32(nlhdr, ETHTOOL_A_MODULE_EEPROM_OFFSET, eeprom->offset);
    mnl_attr_put_u32(nlhdr, ETHTOOL_A_MODULE_EEPROM_LENGTH, eeprom->length);
    mnl_attr_put(nlhdr, ETHTOOL_A_MODULE_EEPROM_DATA, eeprom->length, eeprom->data);

    ret = send_msg(nl);
    if (ret < 0)
        return ret;

    return process_reply(nl, NULL, NULL);
}

struct nl_sock_buff *nl_open_socket() {
    struct nl_sock_buff *nl;
    int enable_ext_ack = 1;
    
    nl = malloc(sizeof(*nl));
    if (!nl) {
        perror("malloc error");
        goto error;
    }

    nl->buff_size = MNL_SOCKET_BUFFER_SIZE;
    nl->buff = malloc(nl->buff_size);
    if (!nl->buff) {
        perror("malloc error");
        goto free_nl;
    }

	nl->sock = mnl_socket_open(NETLINK_GENERIC);
	if (!nl->sock) {
		perror("mnl_socket_open");
		goto free_buff;
	}

    if (mnl_socket_setsockopt(nl->sock, NETLINK_EXT_ACK, &enable_ext_ack, sizeof(enable_ext_ack)) < 0) {
        perror("mnl_socket_setsockopt");
        goto mnl_socket_close;
    }

	if (mnl_socket_bind(nl->sock, 0, MNL_SOCKET_AUTOPID) < 0) {
		perror("mnl_socket_bind");
        goto mnl_socket_close;
	}

    nl->seq = 0;
    nl->port_id = mnl_socket_get_portid(nl->sock);

    return nl;

mnl_socket_close:
    mnl_socket_close(nl->sock);
free_buff:
    free(nl->buff);
free_nl:
    free(nl);
error:
    return NULL;
}

void nl_close_socket(struct nl_sock_buff *nl) {
    mnl_socket_close(nl->sock);

    free(nl->buff);
    free(nl);
}
