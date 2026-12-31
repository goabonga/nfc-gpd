/* SPDX-License-Identifier: MIT */
/* Copyright (c) 2026 Chris <goabonga@pm.me> */

#ifndef NFC_GPD_TAGVIEW_H
#define NFC_GPD_TAGVIEW_H

#include "snapshot.h"

#include <ctui/hexview.h>
#include <ctui/panel.h>

/*
 * Everything known of one tag: what it is, how its reading went, and the
 * records of its NDEF message; or the bytes read from its memory. The view
 * keeps a copy of its tag, which nfc_gpd_tagview_sync() refreshes from
 * each snapshot.
 */
struct nfc_gpd_tagview {
	bool open;
	/* Whether the memory is shown, in place of the rest. */
	bool memory;
	struct nfc_gpd_tag tag;
	/* The first row shown. */
	size_t scroll;
	/* The bytes of the memory of tag. */
	ctui_hexview hex;
};

/* Opens the view on a copy of tag; false, with the view closed, when out
 * of memory. */
bool nfc_gpd_tagview_open(struct nfc_gpd_tagview *view,
			  const struct nfc_gpd_tag *tag);
void nfc_gpd_tagview_close(struct nfc_gpd_tagview *view);

/* Shows the memory of the tag, or goes back to the rest. */
void nfc_gpd_tagview_toggle_memory(struct nfc_gpd_tagview *view);

/* Takes what a snapshot says of the tag; closes the view when the daemon
 * forgot the tag. */
void nfc_gpd_tagview_sync(struct nfc_gpd_tagview *view,
			  const struct nfc_gpd_snapshot *snapshot);

/* Fills an initialised panel with the lines of a tag, wrapped to width
 * columns. */
void nfc_gpd_tagview_fill(ctui_panel *panel, const struct nfc_gpd_tag *tag,
			  int width);

/* Scrolls with the keys of a list, or moves through the memory, shown on
 * width x height cells. True when used. */
bool nfc_gpd_tagview_key(struct nfc_gpd_tagview *view, int key, int width,
			 int height);

/* A turn of the wheel, by rows rows. */
void nfc_gpd_tagview_wheel(struct nfc_gpd_tagview *view, int width, int height,
			   int rows);

/* A left press at (y, x) of the view: on a byte of the memory, it moves
 * to that byte. */
void nfc_gpd_tagview_press(struct nfc_gpd_tagview *view, int width, int y,
			   int x);

void nfc_gpd_tagview_draw(struct nfc_gpd_tagview *view, int y, int x, int width,
			  int height);

#endif /* NFC_GPD_TAGVIEW_H */
