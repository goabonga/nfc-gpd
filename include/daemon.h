/* SPDX-License-Identifier: MIT */
/* Copyright (c) 2026 Chris <goabonga@pm.me> */

#ifndef NFC_GPD_DAEMON_H
#define NFC_GPD_DAEMON_H

#include "wire.h"

#include <stdbool.h>

/* What nfc-daemon answers the clients with, and what they asked of it. */
struct nfc_gpd_daemon {
	/* The latest snapshot, encoded. */
	struct nfc_gpd_wire snapshot;
	/* Set when a client asked to forget the tags that left; whoever
	 * keeps the tags does it and clears this. */
	bool forget;
};

void nfc_gpd_daemon_init(struct nfc_gpd_daemon *daemon);
void nfc_gpd_daemon_free(struct nfc_gpd_daemon *daemon);

/* The nfc_gpd_handler of nfc_gpd_server_serve() for a struct
 * nfc_gpd_daemon. */
int nfc_gpd_daemon_handle(void *context, int type,
			  struct nfc_gpd_reader *request,
			  struct nfc_gpd_wire *answer);

#endif /* NFC_GPD_DAEMON_H */
