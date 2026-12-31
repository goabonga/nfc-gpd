/* SPDX-License-Identifier: MIT */
/* Copyright (c) 2026 Chris <goabonga@pm.me> */

#ifndef NFC_GPD_FEED_H
#define NFC_GPD_FEED_H

#include "backend.h"

/* The environment variable naming a feed for nfc-daemon to use in place of
 * the PC/SC service. */
#define NFC_GPD_FEED_ENV "NFC_GPD_FEED"

/*
 * Makes backend readers and tags described by the text file at path, which
 * is read again at each scan: what the tests change it to is what
 * nfc-daemon sees next. No reader of the machine is touched. A line is one
 * of:
 *
 *   service MESSAGE          the readers cannot be looked for, and why
 *   reader NAME              a reader
 *   tag ATR UID [CONTENT]    what is on the reader above, in hexadecimal
 *
 * where CONTENT is "type2 MEMORY" (the pages of a Type 2 tag), "type4
 * MESSAGE" (the NDEF message of a Type 4 tag), "busy" (a tag another
 * program holds) or "silent" (a tag that answers nothing). Empty lines and
 * lines starting with # are skipped; a file that cannot be read is a
 * service that cannot be reached.
 *
 * Returns 0, or ENOMEM. Release it with backend->free(backend->state).
 */
int nfc_gpd_feed_open(struct nfc_gpd_backend *backend, const char *path);

#endif /* NFC_GPD_FEED_H */
