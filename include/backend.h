/* SPDX-License-Identifier: MIT */
/* Copyright (c) 2026 Chris <goabonga@pm.me> */

#ifndef NFC_GPD_BACKEND_H
#define NFC_GPD_BACKEND_H

#include "snapshot.h"
#include "tagread.h"

/* A reader as a backend sees it at one moment. */
struct nfc_gpd_seen {
	char name[NFC_GPD_NAME_MAX];
	uint32_t state; /* enum nfc_gpd_device_state */
	/* The answer to reset of what is on the reader. */
	uint8_t atr[NFC_GPD_ATR_MAX];
	size_t atr_size;
	/* A number that changes each time something is put on the reader
	 * or taken off it, so that a tag swapped between two looks is not
	 * taken for the one before. */
	uint32_t events;
};

/* What a backend sees at one moment. */
struct nfc_gpd_scan {
	/* Empty, or why the readers cannot be looked for. */
	char service[160];
	struct nfc_gpd_seen seen[NFC_GPD_DEVICES_MAX];
	size_t count;
};

/* What gives nfc-daemon its readers and lets it talk to their tags. */
struct nfc_gpd_backend {
	void *state;
	/* Looks at the readers; never blocks for long. */
	void (*scan)(void *state, struct nfc_gpd_scan *out);
	/* Starts talking to what is on a reader: 0 or an errno value. */
	int (*open)(void *state, const char *reader);
	/* Talks to it, with state as its context. */
	nfc_gpd_transmit transmit;
	/* Stops talking to it. */
	void (*close)(void *state);
	/* Releases the backend. */
	void (*free)(void *state);
};

#endif /* NFC_GPD_BACKEND_H */
