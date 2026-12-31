/* SPDX-License-Identifier: MIT */
/* Copyright (c) 2026 Chris <goabonga@pm.me> */

#ifndef NFC_GPD_SESSION_H
#define NFC_GPD_SESSION_H

#include "backend.h"

#include <stdio.h>

/* How many more times a tag that did not answer is tried while it stays. */
#define NFC_GPD_READ_RETRIES 3

/* A reader the session follows. */
struct nfc_gpd_slot {
	struct nfc_gpd_seen seen;
	/* The id of the tag on it, 0 for none. */
	uint64_t tag;
	unsigned retries;
};

/*
 * The readers and the tags nfc-daemon saw since it started. All of it is
 * kept in memory only: nothing of a tag is ever written anywhere.
 */
struct nfc_gpd_session {
	char service[160];
	struct nfc_gpd_slot slots[NFC_GPD_DEVICES_MAX];
	size_t slot_count;
	/* The tags, the oldest first; when there is no room for a new one
	 * the oldest that left is dropped. */
	struct nfc_gpd_tag tags[NFC_GPD_TAGS_MAX];
	size_t tag_count;
	uint64_t last_id;
	/* Where the readers that come and go are reported, never the
	 * tags; NULL to report nothing. */
	FILE *log;
};

void nfc_gpd_session_init(struct nfc_gpd_session *session, FILE *log);
void nfc_gpd_session_free(struct nfc_gpd_session *session);

/*
 * Looks at the readers with the backend at the time now, in seconds since
 * the epoch: a tag that came is read, a tag that left is dated, a tag that
 * did not answer is tried again. Returns whether anything changed.
 */
bool nfc_gpd_session_update(struct nfc_gpd_session *session,
			    const struct nfc_gpd_backend *backend, double now);

/* Drops the tags that left their reader. Returns how many. */
size_t nfc_gpd_session_forget(struct nfc_gpd_session *session);

/* Replaces the contents of out by the snapshot of the session at now. */
void nfc_gpd_session_snapshot(const struct nfc_gpd_session *session, double now,
			      struct nfc_gpd_wire *out);

#endif /* NFC_GPD_SESSION_H */
