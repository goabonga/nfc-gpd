/* SPDX-License-Identifier: MIT */
/* Copyright (c) 2026 Chris <goabonga@pm.me> */

#include "daemon.h"

#include <string.h>

void nfc_gpd_daemon_init(struct nfc_gpd_daemon *daemon)
{
	memset(daemon, 0, sizeof(*daemon));
	nfc_gpd_wire_init(&daemon->snapshot);
}

void nfc_gpd_daemon_free(struct nfc_gpd_daemon *daemon)
{
	nfc_gpd_wire_free(&daemon->snapshot);
	memset(daemon, 0, sizeof(*daemon));
}

int nfc_gpd_daemon_handle(void *context, int type,
			  struct nfc_gpd_reader *request,
			  struct nfc_gpd_wire *answer)
{
	struct nfc_gpd_daemon *daemon = context;

	(void)request;
	if (type == NFC_GPD_FRAME_FORGET_REQUEST) {
		daemon->forget = true;
		return NFC_GPD_FRAME_FORGOTTEN;
	}
	if (type != NFC_GPD_FRAME_SNAPSHOT_REQUEST)
		return 0;
	nfc_gpd_put_bytes(answer, daemon->snapshot.data, daemon->snapshot.size);
	return NFC_GPD_FRAME_SNAPSHOT;
}
