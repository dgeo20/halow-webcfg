/*
 * lwIP options for the HaLow WNB web configurator.
 *
 * Single-threaded (NO_SYS=1): every lwIP call happens in the webcfg task.
 * IPv4 only, tiny footprint: this stack only serves the management page,
 * the bridged user traffic never goes through it.
 */
#ifndef WEBCFG_LWIPOPTS_H
#define WEBCFG_LWIPOPTS_H

#define NO_SYS                          1
#define SYS_LIGHTWEIGHT_PROT            0
#define LWIP_NETCONN                    0
#define LWIP_SOCKET                     0
#define LWIP_TCPIP_CORE_LOCKING         0

/* ---- memory ------------------------------------------------------------ */
#define MEM_LIBC_MALLOC                 0
#define MEMP_MEM_MALLOC                 0
#if defined(__SIZEOF_POINTER__) && __SIZEOF_POINTER__ == 8
#define MEM_ALIGNMENT                   8   /* 64-bit host test bench */
#else
#define MEM_ALIGNMENT                   4   /* C-SKY ck803 */
#endif
#define MEM_SIZE                        (8 * 1024)
#define MEMP_NUM_PBUF                   16
#define MEMP_NUM_UDP_PCB                5   /* DHCP, 2 discovery, DNS    */
#define MEMP_NUM_TCP_PCB                6
#define MEMP_NUM_TCP_PCB_LISTEN         2
#define MEMP_NUM_TCP_SEG                16
#define MEMP_NUM_ARP_QUEUE              6
#define MEMP_NUM_SYS_TIMEOUT            (LWIP_NUM_SYS_TIMEOUT_INTERNAL + 2)
#define PBUF_POOL_SIZE                  6
#define PBUF_POOL_BUFSIZE               LWIP_MEM_ALIGN_SIZE(TCP_MSS + 40 + PBUF_LINK_ENCAPSULATION_HLEN + PBUF_LINK_HLEN)

/* ---- protocols ----------------------------------------------------------- */
#define LWIP_IPV4                       1
#define LWIP_IPV6                       0
#define LWIP_ARP                        1
#define ARP_TABLE_SIZE                  8
#define ARP_QUEUEING                    1
#define ETHARP_SUPPORT_STATIC_ENTRIES   0
#define LWIP_ETHERNET                   1
#define LWIP_ICMP                       1
#define LWIP_RAW                        1   /* ping / traceroute         */
#define MEMP_NUM_RAW_PCB                1
#define LWIP_DHCP_PROVIDE_DNS_SERVERS   1   /* DNS server from DHCP      */
#define LWIP_DHCP                       1
#define DHCP_DOES_ARP_CHECK             0
#define LWIP_DHCP_CHECK_LINK_UP         0
#define LWIP_AUTOIP                     0
#define LWIP_IGMP                       0
#define LWIP_DNS                        0
#define LWIP_UDP                        1
#define LWIP_TCP                        1
#define IP_REASSEMBLY                   0
#define IP_FRAG                         0
#define IP_FORWARD                      0
#define LWIP_BROADCAST_PING             0
#define LWIP_NETIF_HOSTNAME             1
#define LWIP_NETIF_STATUS_CALLBACK      1
#define LWIP_NETIF_LINK_CALLBACK        0
#define LWIP_SINGLE_NETIF               0
#define LWIP_HAVE_LOOPIF                0
#define LWIP_NETIF_LOOPBACK             0

/* ---- TCP ------------------------------------------------------------------ */
#define TCP_MSS                         1400
#define TCP_WND                         (3 * TCP_MSS)
#define TCP_SND_BUF                     (4 * TCP_MSS)
#define TCP_SND_QUEUELEN                ((4 * (TCP_SND_BUF) + (TCP_MSS - 1)) / (TCP_MSS))
#define TCP_QUEUE_OOSEQ                 0
#define LWIP_TCP_KEEPALIVE              0
#define TCP_LISTEN_BACKLOG              1
#define TCP_DEFAULT_LISTEN_BACKLOG      4

/* ---- checksums: all in software ------------------------------------------ */
#define CHECKSUM_GEN_IP                 1
#define CHECKSUM_GEN_UDP                1
#define CHECKSUM_GEN_TCP                1
#define CHECKSUM_GEN_ICMP               1
#define CHECKSUM_CHECK_IP               1
#define CHECKSUM_CHECK_UDP              1
#define CHECKSUM_CHECK_TCP              1
#define CHECKSUM_CHECK_ICMP             1

/* ---- misc ------------------------------------------------------------------ */
#define LWIP_STATS                      0
#define LWIP_STATS_DISPLAY              0
#define LWIP_RAND()                     ((u32_t)webcfg_rand())
#define LWIP_NOASSERT                   1

/* Taixin added debug prints in ip4.c / ethernet.c: silence them. */
#define lwip_printf(...)                do { } while (0)
#include <stdio.h>   /* etharp_dump() uses printf */

#ifdef __cplusplus
extern "C" {
#endif
unsigned int webcfg_rand(void);
#ifdef __cplusplus
}
#endif

#endif /* WEBCFG_LWIPOPTS_H */
