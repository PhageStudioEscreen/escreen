#pragma once

#include <stdbool.h>

typedef enum {
    USB_DEMO, /* Existing offline editor, never used on the board. */
    USB_READING,
    USB_UNREADABLE,
    USB_NO_UDC,
    USB_UNBOUND,
    USB_AMBIGUOUS,
    USB_OBSERVED
} usb_observation_t;
typedef enum { USB_LINK_UNKNOWN, USB_DETACHED, USB_ENUMERATING, USB_CONFIGURED, USB_SUSPENDED } usb_link_t;
typedef enum { USB_UNKNOWN, USB_NO, USB_YES } usb_fact_t;
typedef enum { USB_NET_NONE, USB_NET_RNDIS, USB_NET_ECM, USB_NET_MULTIPLE } usb_network_kind_t;

typedef struct
{
    usb_observation_t mode;
    usb_link_t link;
    char controller[48], speed[24];
    bool adb, mtp; /* ConfigFS links, not authorization or successful transfers. */
    usb_fact_t adb_service, adb_endpoints, mtp_service;
    usb_network_kind_t network;
    char interface[16], address[20], gateway[16];
    usb_fact_t carrier, ipv4, route;
} usb_info_t;

struct ifaddrs;
void usb_observe(usb_info_t * out, const char * root, const struct ifaddrs * addresses, bool addresses_known);
void device_usb_read(usb_info_t * out);
