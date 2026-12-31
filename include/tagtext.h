/* SPDX-License-Identifier: MIT */
/* Copyright (c) 2026 Chris <goabonga@pm.me> */

#ifndef NFC_GPD_TAGTEXT_H
#define NFC_GPD_TAGTEXT_H

#include "snapshot.h"

/* "empty", "tag present" or "unavailable", for an enum
 * nfc_gpd_device_state. */
const char *nfc_gpd_device_state_name(uint32_t state);

/* The local time of day of seconds since the epoch, as HH:MM:SS. Returns
 * out. */
char *nfc_gpd_clock(char *out, size_t size, double seconds);

/*
 * What the NDEF message of a tag says, on one line: its first text or URI,
 * or the type of its first record, and how many more records it has. Empty
 * for a tag without a message. Returns out.
 */
char *nfc_gpd_tag_summary(const struct nfc_gpd_tag *tag, char *out,
			  size_t size);

#endif /* NFC_GPD_TAGTEXT_H */
