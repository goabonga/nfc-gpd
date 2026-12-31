/* SPDX-License-Identifier: MIT */
/* Copyright (c) 2026 Chris <goabonga@pm.me> */

#ifndef NFC_GPD_SOCKET_H
#define NFC_GPD_SOCKET_H

#include <sys/socket.h>
#include <sys/un.h>

/* The socket of nfc-daemon when nothing else is given. */
#define NFC_GPD_SOCKET_DEFAULT "/run/nfc-gpd/nfc-daemon.sock"

/* NFC_GPD_SOCKET if set, else NFC_GPD_SOCKET_DEFAULT. */
const char *nfc_gpd_socket_default(void);

/* Fills in the address of the Unix socket at path: 0 or ENAMETOOLONG. */
int nfc_gpd_unix_address(struct sockaddr_un *address, const char *path);

#endif /* NFC_GPD_SOCKET_H */
