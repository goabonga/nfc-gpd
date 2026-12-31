/* SPDX-License-Identifier: MIT */
/* Copyright (c) 2026 Chris <goabonga@pm.me> */

#include "tagpage.h"

#include "ndef.h"
#include "tagtext.h"

#include <stdio.h>
#include <string.h>

static const ctui_table_column TAG_COLUMNS[NFC_GPD_TAG_COLUMNS] = {
    [NFC_GPD_TAG_COL_TIME] = {"Seen", 8, 0, CTUI_TABLE_LEFT, false},
    [NFC_GPD_TAG_COL_STATE] = {"State", 7, 0, CTUI_TABLE_LEFT, false},
    [NFC_GPD_TAG_COL_TYPE] = {"Type", 0, 4, CTUI_TABLE_LEFT, false},
    [NFC_GPD_TAG_COL_UID] = {"UID", 20, 0, CTUI_TABLE_LEFT, false},
    [NFC_GPD_TAG_COL_NDEF] = {"NDEF", 0, 4, CTUI_TABLE_LEFT, false},
    [NFC_GPD_TAG_COL_READER] = {"Reader", 0, 3, CTUI_TABLE_LEFT, false},
};

static const ctui_table_column DEVICE_COLUMNS[NFC_GPD_DEVICE_COLUMNS] = {
    [NFC_GPD_DEVICE_COL_NAME] = {"Reader", 0, 3, CTUI_TABLE_LEFT, false},
    [NFC_GPD_DEVICE_COL_STATE] = {"State", 11, 0, CTUI_TABLE_LEFT, false},
    [NFC_GPD_DEVICE_COL_TAG] = {"Tag", 0, 4, CTUI_TABLE_LEFT, false},
};

/* The tag of a row: the latest comes first. */
static const struct nfc_gpd_tag *tag_at(const struct nfc_gpd_tagpage *page,
					size_t row)
{
	const struct nfc_gpd_snapshot *snapshot = page->snapshot;

	if (!snapshot || row >= snapshot->tag_count)
		return NULL;
	return &snapshot->tags[snapshot->tag_count - 1 - row];
}

/* What names a tag in few words: its type and its UID. */
static void tag_name(const struct nfc_gpd_tag *tag, char *out, size_t size)
{
	char uid[3 * NFC_GPD_UID_MAX + 1];

	nfc_gpd_hex(uid, sizeof(uid), tag->uid, tag->uid_size, ":");
	snprintf(out, size, "%s%s%s", tag->type, uid[0] ? " " : "", uid);
}

const char *nfc_gpd_tagpage_tag_cell(const struct nfc_gpd_tagpage *page,
				     size_t row, size_t column)
{
	static char text[NFC_GPD_NDEF_TEXT_MAX + 64];
	const struct nfc_gpd_tag *tag = tag_at(page, row);

	if (!tag)
		return "";
	switch (column) {
	case NFC_GPD_TAG_COL_TIME:
		return nfc_gpd_clock(text, sizeof(text), tag->arrived);
	case NFC_GPD_TAG_COL_STATE:
		return tag->left != 0 ? "left" : "present";
	case NFC_GPD_TAG_COL_TYPE:
		return tag->type;
	case NFC_GPD_TAG_COL_UID:
		return nfc_gpd_hex(text, sizeof(text), tag->uid, tag->uid_size,
				   ":");
	case NFC_GPD_TAG_COL_NDEF:
		return nfc_gpd_tag_summary(tag, text, sizeof(text));
	default:
		return tag->reader;
	}
}

const char *nfc_gpd_tagpage_device_cell(const struct nfc_gpd_tagpage *page,
					size_t row, size_t column)
{
	static char text[256];
	const struct nfc_gpd_snapshot *snapshot = page->snapshot;
	const struct nfc_gpd_device *device;
	const struct nfc_gpd_tag *tag;

	if (!snapshot || row >= snapshot->device_count)
		return "";
	device = &snapshot->devices[row];
	switch (column) {
	case NFC_GPD_DEVICE_COL_NAME:
		return device->name;
	case NFC_GPD_DEVICE_COL_STATE:
		return nfc_gpd_device_state_name(device->state);
	default:
		tag = nfc_gpd_snapshot_tag(snapshot, device->tag);
		if (!tag)
			return "";
		tag_name(tag, text, sizeof(text));
		return text;
	}
}

static const char *tag_cell(void *context, size_t row, size_t column)
{
	return nfc_gpd_tagpage_tag_cell(context, row, column);
}

static const char *device_cell(void *context, size_t row, size_t column)
{
	return nfc_gpd_tagpage_device_cell(context, row, column);
}

void nfc_gpd_tagpage_init(struct nfc_gpd_tagpage *page)
{
	memset(page, 0, sizeof(*page));
	ctui_table_init(&page->tags, TAG_COLUMNS, NFC_GPD_TAG_COLUMNS, 0,
			tag_cell, page);
	ctui_table_init(&page->devices, DEVICE_COLUMNS, NFC_GPD_DEVICE_COLUMNS,
			0, device_cell, page);
}

static void remember(struct nfc_gpd_tagpage *page)
{
	const struct nfc_gpd_tag *tag = nfc_gpd_tagpage_selected(page);

	page->selected_id = tag ? tag->id : 0;
}

void nfc_gpd_tagpage_update(struct nfc_gpd_tagpage *page,
			    const struct nfc_gpd_snapshot *snapshot)
{
	/* On the latest tag, the selection goes to the one that comes. */
	bool latest = page->tags.selected == 0;
	/* Without its tag nor an older one, it goes to the oldest left. */
	size_t selected =
	    latest || !snapshot->tag_count ? 0 : snapshot->tag_count - 1;

	page->snapshot = snapshot;
	ctui_table_set_rows(&page->tags, snapshot->tag_count);
	ctui_table_set_rows(&page->devices, snapshot->device_count);
	for (size_t row = 0; !latest && row < snapshot->tag_count; row++) {
		if (tag_at(page, row)->id > page->selected_id)
			continue;
		/* The tag, or the one before it when it was forgotten. */
		selected = row;
		break;
	}
	if (snapshot->tag_count)
		page->tags.selected = selected;
	remember(page);
}

const struct nfc_gpd_tag *
nfc_gpd_tagpage_selected(const struct nfc_gpd_tagpage *page)
{
	return tag_at(page, page->tags.selected);
}

int nfc_gpd_tagpage_device_rows(const struct nfc_gpd_tagpage *page, int rows)
{
	int wanted = 1 + (int)page->devices.rows;

	if (wanted > NFC_GPD_DEVICE_ROWS_MAX)
		wanted = NFC_GPD_DEVICE_ROWS_MAX;
	/* The tags keep an empty row, their titles and two rows. */
	if (wanted > rows - 4)
		wanted = rows - 4;
	return wanted < 2 ? 0 : wanted;
}

bool nfc_gpd_tagpage_key(struct nfc_gpd_tagpage *page, int key, int height)
{
	ctui_table_event event = ctui_table_key(&page->tags, key, height);

	remember(page);
	return event != CTUI_TABLE_NONE;
}

bool nfc_gpd_tagpage_press(struct nfc_gpd_tagpage *page, int width, int height,
			   int y, int x)
{
	/* The tags stay in the order they came: a title sorts nothing. */
	if (ctui_table_hit(&page->tags, width, height, y, x, NULL, NULL) ==
	    CTUI_TABLE_HEADER)
		return false;
	ctui_table_press(&page->tags, width, height, y, x);
	remember(page);
	return true;
}

void nfc_gpd_tagpage_wheel(struct nfc_gpd_tagpage *page, int height, int rows)
{
	ctui_table_wheel(&page->tags, height, rows);
}

void nfc_gpd_tagpage_draw_devices(struct nfc_gpd_tagpage *page, int y, int x,
				  int width, int height)
{
	ctui_table_draw(&page->devices, y, x, width, height);
}

void nfc_gpd_tagpage_draw_tags(struct nfc_gpd_tagpage *page, int y, int x,
			       int width, int height)
{
	ctui_table_draw(&page->tags, y, x, width, height);
}
