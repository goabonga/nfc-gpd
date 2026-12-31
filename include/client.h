/* SPDX-License-Identifier: MIT */
/* Copyright (c) 2026 Chris <goabonga@pm.me> */

#ifndef NFC_GPD_CLIENT_H
#define NFC_GPD_CLIENT_H

#include "snapshot.h"

/*
 * Asks the daemon listening on the socket at path for its latest snapshot.
 * Returns 0, or an errno value: ENOENT or ECONNREFUSED when no daemon
 * listens there, EACCES when the socket is not for this user,
 * EPROTONOSUPPORT for a daemon of another protocol version, EPROTO for an
 * answer that cannot be read. Release the snapshot with
 * nfc_gpd_snapshot_free().
 */
int nfc_gpd_client_fetch(const char *path, struct nfc_gpd_snapshot *out);

/* Asks that daemon to forget the tags that left their reader. Returns 0 or
 * an errno value, as nfc_gpd_client_fetch() does. */
int nfc_gpd_client_forget(const char *path);

#endif /* NFC_GPD_CLIENT_H */
