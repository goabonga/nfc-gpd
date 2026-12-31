/* SPDX-License-Identifier: MIT */
/* Copyright (c) 2026 Chris <goabonga@pm.me> */

#include "tagview.h"

#include "ndef.h"
#include "tagtext.h"

#include <ctui/text.h>
#include <ctui/textview.h>
#include <curses.h>
#include <stdio.h>
#include <string.h>

/* The columns before a value, and before what a record holds. */
#define LABEL_WIDTH 18
#define RECORD_INDENT 5
/* The bytes shown of a payload that is neither a text nor a URI. */
#define PAYLOAD_SHOWN 16
/* The narrowest a wrapped text is cut to. */
#define WRAP_MIN 16
/* The rows above the bytes of the memory: what they are, and an empty
 * one. */
#define MEMORY_TOP 2

/* Points the bytes shown at the memory of the tag, keeping the place. */
static void show_memory(struct nfc_gpd_tagview *view)
{
	size_t cursor = view->hex.cursor, top = view->hex.top;

	ctui_hexview_init(&view->hex, view->tag.memory, view->tag.memory_size);
	if (ctui_hexview_goto(&view->hex, cursor))
		view->hex.top = top;
}

bool nfc_gpd_tagview_open(struct nfc_gpd_tagview *view,
			  const struct nfc_gpd_tag *tag)
{
	nfc_gpd_tagview_close(view);
	view->open = nfc_gpd_tag_copy(&view->tag, tag);
	if (view->open)
		ctui_hexview_init(&view->hex, view->tag.memory,
				  view->tag.memory_size);
	return view->open;
}

void nfc_gpd_tagview_close(struct nfc_gpd_tagview *view)
{
	if (view->open)
		nfc_gpd_tag_free(&view->tag);
	view->open = false;
	view->memory = false;
	view->scroll = 0;
}

void nfc_gpd_tagview_toggle_memory(struct nfc_gpd_tagview *view)
{
	if (view->open)
		view->memory = !view->memory;
}

void nfc_gpd_tagview_sync(struct nfc_gpd_tagview *view,
			  const struct nfc_gpd_snapshot *snapshot)
{
	const struct nfc_gpd_tag *tag;
	struct nfc_gpd_tag copy;

	if (!view->open)
		return;
	tag = nfc_gpd_snapshot_tag(snapshot, view->tag.id);
	if (!tag) {
		nfc_gpd_tagview_close(view);
		return;
	}
	/* A tag only changes when its reading goes on, and when it
	 * leaves. */
	if (tag->left == view->tag.left && tag->read == view->tag.read &&
	    tag->memory_size == view->tag.memory_size &&
	    tag->ndef_size == view->tag.ndef_size &&
	    tag->has_ndef == view->tag.has_ndef)
		return;
	if (!nfc_gpd_tag_copy(&copy, tag))
		return;
	nfc_gpd_tag_free(&view->tag);
	view->tag = copy;
	show_memory(view);
}

static void row(ctui_panel *panel, const char *label, const char *value)
{
	char line[512];

	if (!value[0])
		return;
	snprintf(line, sizeof(line), "  %-*s %s", LABEL_WIDTH, label, value);
	ctui_panel_add_line(panel, line);
}

/* Adds text under a record, on as many lines as width asks for. */
static void wrapped(ctui_panel *panel, const char *text, int width)
{
	size_t columns = width > RECORD_INDENT + WRAP_MIN
			     ? (size_t)(width - RECORD_INDENT)
			     : WRAP_MIN;
	size_t left = strlen(text);
	char line[NFC_GPD_NDEF_TEXT_MAX + RECORD_INDENT + 1];

	do {
		size_t bytes = ctui_line_byte(text, left, columns);

		/* A character wider than the line still goes forward. */
		if (!bytes && left)
			bytes = 1;
		snprintf(line, sizeof(line), "%*s%.*s", RECORD_INDENT, "",
			 (int)bytes, text);
		ctui_panel_add_line(panel, line);
		text += bytes;
		left -= bytes;
	} while (left);
}

static void record_lines(ctui_panel *panel,
			 const struct nfc_gpd_ndef_record *record, size_t rank,
			 int width)
{
	char name[200], line[512], hex[3 * PAYLOAD_SHOWN + 1];
	size_t shown = record->payload_size < PAYLOAD_SHOWN
			   ? record->payload_size
			   : PAYLOAD_SHOWN;

	nfc_gpd_ndef_describe(record, name, sizeof(name));
	if (record->kind == NFC_GPD_NDEF_TEXT && record->language[0])
		snprintf(line, sizeof(line), "  %zu. %s (%s)%s", rank, name,
			 record->language, record->cut ? ", cut" : "");
	else
		snprintf(line, sizeof(line), "  %zu. %s%s", rank, name,
			 record->cut ? ", cut" : "");
	ctui_panel_add_line(panel, line);
	if (record->kind != NFC_GPD_NDEF_OTHER) {
		wrapped(panel, record->text, width);
		return;
	}
	if (!record->payload_size)
		return;
	nfc_gpd_hex(hex, sizeof(hex), record->payload, shown, " ");
	snprintf(line, sizeof(line), "%zu byte%s: %s%s", record->payload_size,
		 record->payload_size > 1 ? "s" : "", hex,
		 shown < record->payload_size ? " ..." : "");
	wrapped(panel, line, width);
}

static void ndef_lines(ctui_panel *panel, const struct nfc_gpd_tag *tag,
		       int width)
{
	static struct nfc_gpd_ndef ndef;

	if (!tag->has_ndef)
		return;
	ctui_panel_section(panel, "NDEF message");
	if (!tag->ndef_size) {
		ctui_panel_add_line(panel, "  The message is empty.");
		return;
	}
	nfc_gpd_ndef_parse(tag->ndef, tag->ndef_size, &ndef);
	for (size_t i = 0; i < ndef.count; i++)
		record_lines(panel, &ndef.records[i], i + 1, width);
	if (ndef.more)
		ctui_panel_add_line(panel, "  The message holds more records.");
	if (ndef.error) {
		char line[256];

		snprintf(line, sizeof(line), "  The message is damaged: %s.",
			 ndef.error);
		ctui_panel_add_line(panel, line);
	}
}

void nfc_gpd_tagview_fill(ctui_panel *panel, const struct nfc_gpd_tag *tag,
			  int width)
{
	char text[256], clock[16];

	ctui_panel_section(panel, "Tag");
	row(panel, "Type", tag->type);
	row(panel, "UID",
	    nfc_gpd_hex(text, sizeof(text), tag->uid, tag->uid_size, ":"));
	row(panel, "Technology", tag->technology);
	row(panel, "Answer to reset",
	    nfc_gpd_hex(text, sizeof(text), tag->atr, tag->atr_size, " "));
	row(panel, "Reader", tag->reader);
	row(panel, "Came at",
	    nfc_gpd_clock(clock, sizeof(clock), tag->arrived));
	if (tag->left != 0)
		row(panel, "Left at",
		    nfc_gpd_clock(clock, sizeof(clock), tag->left));
	else
		row(panel, "Left at", "still on the reader");

	ctui_panel_section(panel, "Reading");
	row(panel, "Result", nfc_gpd_tag_read_name(tag->read));
	if (tag->memory_size || tag->memory_cut) {
		snprintf(text, sizeof(text), "%zu byte%s read%s",
			 tag->memory_size, tag->memory_size > 1 ? "s" : "",
			 tag->memory_cut ? ", the rest was left" : "");
		row(panel, "Memory", text);
	}
	if (tag->capacity) {
		snprintf(text, sizeof(text), "%u bytes for an NDEF message",
			 (unsigned)tag->capacity);
		row(panel, "Capacity", text);
	}
	if (tag->access == NFC_GPD_ACCESS_WRITABLE)
		row(panel, "Access", "the message can be replaced");
	else if (tag->access == NFC_GPD_ACCESS_READ_ONLY)
		row(panel, "Access", "the message is read-only");
	ndef_lines(panel, tag, width);
}

/* The rows the tag takes at width, and the highest first row. */
static size_t max_scroll(const struct nfc_gpd_tagview *view, int width,
			 int height)
{
	ctui_panel panel;
	ctui_panel_layout layout;
	size_t rows;

	ctui_panel_init(&panel);
	nfc_gpd_tagview_fill(&panel, &view->tag, width);
	ctui_panel_arrange(&panel, width, false, &layout);
	rows = layout.rows;
	ctui_panel_layout_free(&layout);
	ctui_panel_free(&panel);
	return height > 0 && rows > (size_t)height ? rows - (size_t)height : 0;
}

static void scroll_by(struct nfc_gpd_tagview *view, long rows, size_t max)
{
	if (rows < 0 && (size_t)-rows > view->scroll)
		view->scroll = 0;
	else if (rows < 0)
		view->scroll -= (size_t)-rows;
	else
		view->scroll += (size_t)rows;
	if (view->scroll > max)
		view->scroll = max;
}

bool nfc_gpd_tagview_key(struct nfc_gpd_tagview *view, int key, int width,
			 int height)
{
	size_t max;
	long page = height > 1 ? height - 1 : 1;

	if (view->memory) {
		size_t rows =
		    height > MEMORY_TOP ? (size_t)(height - MEMORY_TOP) : 1;

		/* The bytes are only looked at: none is selected. */
		if (key == 'j')
			key = KEY_DOWN;
		else if (key == 'k')
			key = KEY_UP;
		if (key != KEY_DOWN && key != KEY_UP && key != KEY_LEFT &&
		    key != KEY_RIGHT && key != KEY_NPAGE && key != KEY_PPAGE &&
		    key != KEY_HOME && key != KEY_END)
			return false;
		ctui_hexview_key(&view->hex, key, rows);
		return true;
	}
	max = max_scroll(view, width, height);
	switch (key) {
	case KEY_DOWN:
	case 'j':
		scroll_by(view, 1, max);
		return true;
	case KEY_UP:
	case 'k':
		scroll_by(view, -1, max);
		return true;
	case KEY_NPAGE:
		scroll_by(view, page, max);
		return true;
	case KEY_PPAGE:
		scroll_by(view, -page, max);
		return true;
	case KEY_HOME:
		view->scroll = 0;
		return true;
	case KEY_END:
		view->scroll = max;
		return true;
	default:
		return false;
	}
}

void nfc_gpd_tagview_wheel(struct nfc_gpd_tagview *view, int width, int height,
			   int rows)
{
	if (view->memory) {
		size_t shown =
		    height > MEMORY_TOP ? (size_t)(height - MEMORY_TOP) : 1;
		size_t top = view->hex.top;

		if (rows < 0)
			top = (size_t)-rows > top ? 0 : top - (size_t)-rows;
		else
			top += (size_t)rows;
		ctui_hexview_scroll_to(&view->hex, shown, top);
		return;
	}
	scroll_by(view, rows, max_scroll(view, width, height));
}

void nfc_gpd_tagview_press(struct nfc_gpd_tagview *view, int width, int y,
			   int x)
{
	if (!view->memory || y < MEMORY_TOP)
		return;
	ctui_hexview_press(&view->hex, width, y - MEMORY_TOP, x);
	ctui_hexview_release(&view->hex);
}

/* What the bytes shown are, then the bytes. */
static void draw_memory(struct nfc_gpd_tagview *view, int y, int x, int width,
			int height)
{
	const struct nfc_gpd_tag *tag = &view->tag;
	char uid[3 * NFC_GPD_UID_MAX + 1], line[256];

	nfc_gpd_hex(uid, sizeof(uid), tag->uid, tag->uid_size, ":");
	if (!tag->memory_size)
		snprintf(line, sizeof(line),
			 "Nothing was read from the memory of %s %s", tag->type,
			 uid);
	else
		snprintf(line, sizeof(line),
			 "Memory of %s %s: %zu byte%s, at byte %zu%s",
			 tag->type, uid, tag->memory_size,
			 tag->memory_size > 1 ? "s" : "", view->hex.cursor,
			 tag->memory_cut ? "; the rest was left" : "");
	ctui_put(y, x + 2, width - 4, line, ctui_attr(CTUI_PAIR_HEADING, true));
	if (tag->memory_size && height > MEMORY_TOP)
		ctui_hexview_draw(&view->hex, y + MEMORY_TOP, x, width,
				  height - MEMORY_TOP, true);
}

void nfc_gpd_tagview_draw(struct nfc_gpd_tagview *view, int y, int x, int width,
			  int height)
{
	ctui_panel panel;
	ctui_panel_layout layout;

	if (view->memory) {
		draw_memory(view, y, x, width, height);
		return;
	}
	ctui_panel_init(&panel);
	nfc_gpd_tagview_fill(&panel, &view->tag, width);
	ctui_panel_arrange(&panel, width, false, &layout);
	/* A narrower screen or a tag that left may have fewer rows. */
	if (height > 0 && layout.rows > (size_t)height) {
		if (view->scroll > layout.rows - (size_t)height)
			view->scroll = layout.rows - (size_t)height;
	} else {
		view->scroll = 0;
	}
	ctui_panel_draw(&panel, &layout, y, x, height, view->scroll);
	ctui_panel_layout_free(&layout);
	ctui_panel_free(&panel);
}
