/* SPDX-License-Identifier: MIT */
/* Copyright (c) 2026 Chris <goabonga@pm.me> */

#ifndef NFC_GPD_SNAPSHOT_H
#define NFC_GPD_SNAPSHOT_H

#include "tag.h"
#include "wire.h"

#include <stdbool.h>
#include <stddef.h>

/* The most readers and tags a snapshot carries. */
#define NFC_GPD_DEVICES_MAX 16
#define NFC_GPD_TAGS_MAX 64

/* The tags of the sections of a snapshot. */
enum nfc_gpd_section {
	NFC_GPD_SECTION_TIME = 1,
	NFC_GPD_SECTION_SERVICE = 2,
	NFC_GPD_SECTION_DEVICES = 3,
	NFC_GPD_SECTION_TAGS = 4,
};

enum nfc_gpd_device_state {
	/* Nothing is on the reader. */
	NFC_GPD_DEVICE_EMPTY = 0,
	/* A tag is on the reader. */
	NFC_GPD_DEVICE_TAG = 1,
	/* The reader does not say what is on it. */
	NFC_GPD_DEVICE_UNAVAILABLE = 2,
};

/* A reader the daemon found. */
struct nfc_gpd_device {
	char name[NFC_GPD_NAME_MAX];
	uint32_t state; /* enum nfc_gpd_device_state */
	/* The id of the tag on it, 0 for none. */
	uint64_t tag;
};

/* What nfc-daemon knew at one moment. */
struct nfc_gpd_snapshot {
	/* Seconds since the epoch at which the daemon looked. */
	double time;
	/* Empty, or why the daemon cannot look for readers. */
	char service[160];
	struct nfc_gpd_device devices[NFC_GPD_DEVICES_MAX];
	size_t device_count;
	/* The tags of the session, the oldest first. */
	struct nfc_gpd_tag *tags;
	size_t tag_count;
	/* Whether the daemon sent the sections. */
	bool has_devices, has_tags;
};

void nfc_gpd_snapshot_free(struct nfc_gpd_snapshot *snapshot);

/* Appends the sections of snapshot to w. */
void nfc_gpd_snapshot_encode(struct nfc_gpd_wire *w,
			     const struct nfc_gpd_snapshot *snapshot);

/*
 * Reads the sections of a payload, skipping the tags it does not know. The
 * result is empty when this returns false (a damaged payload); release it
 * with nfc_gpd_snapshot_free() otherwise.
 */
bool nfc_gpd_snapshot_decode(struct nfc_gpd_snapshot *snapshot,
			     const void *data, size_t size);

/* The tag of a snapshot with that id, NULL when it has none. */
const struct nfc_gpd_tag *
nfc_gpd_snapshot_tag(const struct nfc_gpd_snapshot *snapshot, uint64_t id);

#endif /* NFC_GPD_SNAPSHOT_H */
