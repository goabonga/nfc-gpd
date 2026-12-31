/* SPDX-License-Identifier: MIT */
/* Copyright (c) 2026 Chris <goabonga@pm.me> */

#ifndef NFC_GPD_TAGPAGE_H
#define NFC_GPD_TAGPAGE_H

#include "snapshot.h"

#include <ctui/table.h>

enum nfc_gpd_tag_column {
	NFC_GPD_TAG_COL_TIME,
	NFC_GPD_TAG_COL_STATE,
	NFC_GPD_TAG_COL_TYPE,
	NFC_GPD_TAG_COL_UID,
	NFC_GPD_TAG_COL_NDEF,
	NFC_GPD_TAG_COL_READER,
	NFC_GPD_TAG_COLUMNS,
};

enum nfc_gpd_device_column {
	NFC_GPD_DEVICE_COL_NAME,
	NFC_GPD_DEVICE_COL_STATE,
	NFC_GPD_DEVICE_COL_TAG,
	NFC_GPD_DEVICE_COLUMNS,
};

/* The most rows the readers take, their titles included. */
#define NFC_GPD_DEVICE_ROWS_MAX 5

/*
 * The readers and the tags of a snapshot as two tables: the readers as the
 * daemon lists them, the tags of the session with the latest first. The
 * selection follows its tag from one snapshot to the next, and goes to a
 * tag that comes while the latest is selected. The tables read the snapshot
 * given to nfc_gpd_tagpage_update(), which must stay alive until the next
 * call.
 */
struct nfc_gpd_tagpage {
	ctui_table tags, devices;
	const struct nfc_gpd_snapshot *snapshot;
	uint64_t selected_id;
};

void nfc_gpd_tagpage_init(struct nfc_gpd_tagpage *page);

/* Shows another snapshot, keeping the selection. */
void nfc_gpd_tagpage_update(struct nfc_gpd_tagpage *page,
			    const struct nfc_gpd_snapshot *snapshot);

/* The selected tag, NULL when there is none. */
const struct nfc_gpd_tag *
nfc_gpd_tagpage_selected(const struct nfc_gpd_tagpage *page);

/* The text of a cell of the tags and of the readers, as the tables show
 * it; it stays valid until the next call. */
const char *nfc_gpd_tagpage_tag_cell(const struct nfc_gpd_tagpage *page,
				     size_t row, size_t column);
const char *nfc_gpd_tagpage_device_cell(const struct nfc_gpd_tagpage *page,
					size_t row, size_t column);

/* The rows the readers take in a body of rows rows, their titles
 * included. */
int nfc_gpd_tagpage_device_rows(const struct nfc_gpd_tagpage *page, int rows);

/* Moves the selection of the tags with the keys of a table shown on height
 * rows. True when used. */
bool nfc_gpd_tagpage_key(struct nfc_gpd_tagpage *page, int key, int height);

/* A left press at (y, x) of the tags, shown on width x height cells. */
bool nfc_gpd_tagpage_press(struct nfc_gpd_tagpage *page, int width, int height,
			   int y, int x);

/* A turn of the wheel over the tags, by rows rows. */
void nfc_gpd_tagpage_wheel(struct nfc_gpd_tagpage *page, int height, int rows);

void nfc_gpd_tagpage_draw_devices(struct nfc_gpd_tagpage *page, int y, int x,
				  int width, int height);
void nfc_gpd_tagpage_draw_tags(struct nfc_gpd_tagpage *page, int y, int x,
			       int width, int height);

#endif /* NFC_GPD_TAGPAGE_H */
