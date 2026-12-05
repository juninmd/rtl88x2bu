/******************************************************************************
 *
 * Copyright(c) 2007 - 2017 Realtek Corporation.
 *
 * This program is free software; you can redistribute it and/or modify it
 * under the terms of version 2 of the GNU General Public License as
 * published by the Free Software Foundation.
 *
 * This program is distributed in the hope that it will be useful, but WITHOUT
 * ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or
 * FITNESS FOR A PARTICULAR PURPOSE. See the GNU General Public License for
 * more details.
 *
 *****************************************************************************/
#define _RTW_BR_EXT_C_

#ifdef __KERNEL__
	#include <linux/if_arp.h>
	#include <net/ip.h>
	#include <net/ipx.h>
	#include <linux/atalk.h>
	#include <linux/udp.h>
	#include <linux/if_pppox.h>
#endif

#if 1	/* rtw_wifi_driver */
	#include <drv_types.h>
#else	/* rtw_wifi_driver */
	#include "./8192cd_cfg.h"

	#ifndef __KERNEL__
		#include "./sys-support.h"
	#endif

	#include "./8192cd.h"
	#include "./8192cd_headers.h"
	#include "./8192cd_br_ext.h"
	#include "./8192cd_debug.h"
#endif /* rtw_wifi_driver */

#ifdef CL_IPV6_PASS
	#ifdef __KERNEL__
		#include <linux/ipv6.h>
		#include <linux/icmpv6.h>
		#include <net/ndisc.h>
		#if (LINUX_VERSION_CODE >= KERNEL_VERSION(2, 6, 24))
			#include <net/ip6_checksum.h>
		#else
			#include <net/checksum.h>
		#endif
	#endif
#endif

#ifdef CONFIG_BR_EXT

/* #define BR_EXT_DEBUG */

#define NAT25_IPV4		01
#define NAT25_IPV6		02
#define NAT25_IPX		03
#define NAT25_APPLE		04
#define NAT25_PPPOE		05

#define RTL_RELAY_TAG_LEN (ETH_ALEN)
#define TAG_HDR_LEN		4

#define MAGIC_CODE		0x8186
#define MAGIC_CODE_LEN	2
#define WAIT_TIME_PPPOE	5	/* waiting time for pppoe server in sec */

/*-----------------------------------------------------------------
  How database records network address:
           0    1    2    3    4    5    6    7    8    9   10
        |----|----|----|----|----|----|----|----|----|----|----|
  IPv4  |type|                             |      IP addr      |
  IPX   |type|      Net addr     |          Node addr          |
  IPX   |type|      Net addr     |Sckt addr|
  Apple |type| Network |node|
  PPPoE |type|   SID   |           AC MAC            |
-----------------------------------------------------------------*/


/* Find a tag in pppoe frame and return the pointer */
static __inline__ unsigned char *__nat25_find_pppoe_tag(struct pppoe_hdr *ph, unsigned short type)
{
	unsigned char *cur_ptr, *start_ptr;
	unsigned short tagLen, tagType;

	start_ptr = cur_ptr = (unsigned char *)ph->tag;
	while ((cur_ptr - start_ptr) < ntohs(ph->length)) {
		/* prevent un-alignment access */
		tagType = (unsigned short)((cur_ptr[0] << 8) + cur_ptr[1]);
		tagLen  = (unsigned short)((cur_ptr[2] << 8) + cur_ptr[3]);
		if (tagType == type)
			return cur_ptr;
		cur_ptr = cur_ptr + TAG_HDR_LEN + tagLen;
	}
	return 0;
}


static __inline__ int __nat25_add_pppoe_tag(struct sk_buff *skb, struct pppoe_tag *tag)
{
	struct pppoe_hdr *ph = (struct pppoe_hdr *)(skb->data + ETH_HLEN);
	int data_len;

	data_len = tag->tag_len + TAG_HDR_LEN;
	if (skb_tailroom(skb) < data_len) {
		_DEBUG_ERR("skb_tailroom() failed in add SID tag!\n");
		return -1;
	}

	skb_put(skb, data_len);
	/* have a room for new tag */
	memmove(((unsigned char *)ph->tag + data_len), (unsigned char *)ph->tag, ntohs(ph->length));
	ph->length = htons(ntohs(ph->length) + data_len);
	memcpy((unsigned char *)ph->tag, tag, data_len);
	return data_len;
}

static int skb_pull_and_merge(struct sk_buff *skb, unsigned char *src, int len)
{
	int tail_len;
	unsigned long end, tail;

	if ((src + len) > skb_tail_pointer(skb) || skb->len < len)
		return -1;

	tail = (unsigned long)skb_tail_pointer(skb);
	end = (unsigned long)src + len;
	if (tail < end)
		return -1;

	tail_len = (int)(tail - end);
	if (tail_len > 0)
		memmove(src, src + len, tail_len);

	skb_trim(skb, skb->len - len);
	return 0;
}

static __inline__ unsigned long __nat25_timeout(_adapter *priv)
{
	unsigned long timeout;

	timeout = jiffies - NAT25_AGEING_TIME * HZ;

	return timeout;
}


static __inline__ int  __nat25_has_expired(_adapter *priv,
		struct nat25_network_db_entry *fdb)
{
	if (time_before_eq(fdb->ageing_timer, __nat25_timeout(priv)))
		return 1;

	return 0;
}


/* Optimized network address generation - eliminates memset+memcpy overhead */
static __inline__ void __nat25_generate_ipv4_network_addr(unsigned char *networkAddr,
		unsigned int *ipAddr)
{
	/* Pre-compute constant parts, only ipv4 bytes vary */
	networkAddr[0] = NAT25_IPV4;
	networkAddr[1] = 0;
	networkAddr[2] = 0;
	networkAddr[3] = 0;
	networkAddr[4] = 0;
	networkAddr[5] = 0;
	networkAddr[6] = 0;
	networkAddr[7] = (u8)((*ipAddr) >> 24);
	networkAddr[8] = (u8)((*ipAddr) >> 16);
	networkAddr[9] = (u8)((*ipAddr) >> 8);
	networkAddr[10] = (u8)(*ipAddr);
}


/* Cache for network database entries to avoid repeated malloc/free */
#define NAT25_DB_CACHE_SIZE 16

struct nat25_db_cache_entry {
	unsigned char networkAddr[MAX_NETWORK_ADDR_LEN];
	unsigned char macAddr[ETH_ALEN];
	systime ageing_timer;
	int valid;
	_rtw_listhead list;
};

static struct nat25_db_cache_entry nat25_db_cache[NAT25_DB_CACHE_SIZE];
static int nat25_db_cache_initialized = 0;

/* Initialize the cache pool */
static void __init nat25_db_cache_init(void)
{
	int i;
	if (nat25_db_cache_initialized)
		return;
	_rtw_memset(nat25_db_cache, 0, sizeof(nat25_db_cache));
	for (i = 0; i < NAT25_DB_CACHE_SIZE; i++) {
		_rtw_init_listhead(&nat25_db_cache[i].list);
		nat25_db_cache[i].valid = 0;
	}
	nat25_db_cache_initialized = 1;
}

/* Find an entry in the cache by network address */
static struct nat25_db_cache_entry *
__nat25_db_cache_find(unsigned char *networkAddr)
{
	int i;

	if (!nat25_db_cache_initialized)
		nat25_db_cache_init();

	for (i = 0; i < NAT25_DB_CACHE_SIZE; i++) {
		if (nat25_db_cache[i].valid &&
		    !memcmp(nat25_db_cache[i].networkAddr, networkAddr, MAX_NETWORK_ADDR_LEN)) {
			return &nat25_db_cache[i];
		}
	}
	return NULL;
}

/* Add an entry to the cache, evicting the oldest if full */
static void __nat25_db_cache_add(struct nat25_db_cache_entry *entry)
{
	int i, oldest = 0;
	systime oldest_time = jiffies;

	if (!nat25_db_cache_initialized)
		nat25_db_cache_init();

	/* Find oldest entry */
	for (i = 0; i < NAT25_DB_CACHE_SIZE; i++) {
		if (!nat25_db_cache[i].valid ||
		    time_before(nat25_db_cache[i].ageing_timer, oldest_time)) {
			oldest_time = nat25_db_cache[i].ageing_timer;
			oldest = i;
		}
	}

	/* Replace oldest entry */
	_rtw_memset(&nat25_db_cache[oldest], 0, sizeof(nat25_db_cache[oldest]));
	_rtw_memcpy(nat25_db_cache[oldest].networkAddr, entry->networkAddr, MAX_NETWORK_ADDR_LEN);
	_rtw_memcpy(nat25_db_cache[oldest].macAddr, entry->macAddr, ETH_ALEN);
	nat25_db_cache[oldest].ageing_timer = entry->ageing_timer;
	nat25_db_cache[oldest].valid = 1;
}


static __inline__ void __nat25_generate_ipx_network_addr_with_node(unsigned char *networkAddr,
		unsigned int *ipxNetAddr, unsigned char *ipxNodeAddr)
{
	networkAddr[0] = NAT25_IPX;
	networkAddr[1] = 0;
	networkAddr[2] = 0;
	networkAddr[3] = 0;
	networkAddr[4] = 0;
	_rtw_memcpy(networkAddr + 1, (unsigned char *)ipxNetAddr, 4);
	_rtw_memcpy(networkAddr + 5, ipxNodeAddr, 6);
}


static __inline__ void __nat25_generate_ipx_network_addr_with_socket(unsigned char *networkAddr,
		unsigned int *ipxNetAddr, unsigned short *ipxSocketAddr)
{
	networkAddr[0] = NAT25_IPX;
	networkAddr[1] = 0;
	networkAddr[2] = 0;
	networkAddr[3] = 0;
	networkAddr[4] = 0;
	_rtw_memcpy(networkAddr + 1, (unsigned char *)ipxNetAddr, 4);
	_rtw_memcpy(networkAddr + 5, (unsigned char *)ipxSocketAddr, 2);
}


static __inline__ void __nat25_generate_apple_network_addr(unsigned char *networkAddr,
		unsigned short *network, unsigned char *node)
{
	networkAddr[0] = NAT25_APPLE;
	networkAddr[1] = 0;
	networkAddr[2] = 0;
	networkAddr[3] = 0;
	networkAddr[4] = 0;
	_rtw_memcpy(networkAddr + 1, (unsigned char *)network, 2);
	networkAddr[3] = *node;
}


static __inline__ void __nat25_generate_pppoe_network_addr(unsigned char *networkAddr,
		unsigned char *ac_mac, unsigned short *sid)
{
	networkAddr[0] = NAT25_PPPOE;
	networkAddr[1] = 0;
	networkAddr[2] = 0;
	networkAddr[3] = 0;
	networkAddr[4] = 0;
	_rtw_memcpy(networkAddr + 1, (unsigned char *)sid, 2);
	_rtw_memcpy(networkAddr + 3, (unsigned char *)ac_mac, 6);
}


#ifdef CL_IPV6_PASS
static  void __nat25_generate_ipv6_network_addr(unsigned char *networkAddr,
		unsigned int *ipAddr)
{
	memset(networkAddr, 0, MAX_NETWORK_ADDR_LEN);

	networkAddr[0] = NAT25_IPV6;
	memcpy(networkAddr + 1, (unsigned char *)ipAddr, 16);
}