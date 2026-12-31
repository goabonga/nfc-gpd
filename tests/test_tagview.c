/* SPDX-License-Identifier: MIT */
/* Copyright (c) 2026 Chris <goabonga@pm.me> */

#include "fixture.h"
#include "tagview.h"

#include <curses.h>

static const uint8_t hello[] = {0xd1, 0x01, 0x08, 'T', 0x02, 'e',
				'n',  'H',  'e',  'l', 'l',  'o'};
/* A text, a URI and a MIME record of 20 bytes. */
static const uint8_t three[] = {
    0x91, 0x01, 0x08, 'T',  0x02, 'e',	'n',  'H',  'e',  'l',	'l',  'o',
    0x11, 0x01, 0x04, 'U',  0x04, 'a',	'.',  'b',  0x52, 0x03, 0x14, 'a',
    '/',  'b',	0x00, 0x01, 0x02, 0x03, 0x04, 0x05, 0x06, 0x07, 0x08, 0x09,
    0x0a, 0x0b, 0x0c, 0x0d, 0x0e, 0x0f, 0x10, 0x11, 0x12, 0x13};

static struct nfc_gpd_tag tag;
static ctui_panel panel;

static void reset(void)
{
	memset(&tag, 0, sizeof(tag));
	tag.id = 4;
	tag.arrived = 3661;
	tag.uid[0] = 0x04;
	tag.uid[1] = 0xab;
	tag.uid_size = 2;
	tag.atr[0] = 0x3b;
	tag.atr[1] = 0x80;
	tag.atr_size = 2;
	snprintf(tag.type, sizeof(tag.type), "NTAG");
	snprintf(tag.technology, sizeof(tag.technology), "ISO 14443 Type A");
	snprintf(tag.reader, sizeof(tag.reader), "Reader A");
}

static void fill(int width)
{
	ctui_panel_free(&panel);
	ctui_panel_init(&panel);
	nfc_gpd_tagview_fill(&panel, &tag, width);
}

/* Whether a line of the panel is text. */
static bool has(const char *text)
{
	for (size_t i = 0; i < panel.count; i++)
		if (panel.lines[i].text &&
		    strcmp(panel.lines[i].text, text) == 0)
			return true;
	return false;
}

/* Whether a line of the panel holds text. */
static bool holds(const char *text)
{
	for (size_t i = 0; i < panel.count; i++)
		if (panel.lines[i].text && strstr(panel.lines[i].text, text))
			return true;
	return false;
}

static void test_tag_lines(void)
{
	reset();
	fill(80);
	CHECK(has("Tag"));
	CHECK(has("  Type               NTAG"));
	CHECK(has("  UID                04:AB"));
	CHECK(has("  Technology         ISO 14443 Type A"));
	CHECK(has("  Answer to reset    3B 80"));
	CHECK(has("  Reader             Reader A"));
	CHECK(has("  Came at            01:01:01"));
	CHECK(has("  Left at            still on the reader"));
	CHECK(has("Reading"));
	CHECK(holds("  Result             "));
	/* What is not known is left out. */
	CHECK(!holds("Memory") && !holds("Capacity") && !holds("Access"));
	CHECK(!has("NDEF message"));
	tag.left = 7322;
	tag.uid_size = 0;
	tag.read = NFC_GPD_READ_DONE;
	tag.memory_size = 1;
	tag.capacity = 48;
	tag.access = NFC_GPD_ACCESS_READ_ONLY;
	fill(80);
	CHECK(has("  Left at            02:02:02"));
	CHECK(!holds("UID"));
	CHECK(has("  Memory             1 byte read"));
	CHECK(has("  Capacity           48 bytes for an NDEF message"));
	CHECK(has("  Access             the message is read-only"));
	tag.memory_size = 64;
	tag.memory_cut = true;
	tag.access = NFC_GPD_ACCESS_WRITABLE;
	fill(80);
	CHECK(has("  Memory             64 bytes read, the rest was left"));
	CHECK(has("  Access             the message can be replaced"));
}

static void test_message_lines(void)
{
	reset();
	tag.has_ndef = true;
	fill(80);
	CHECK(has("NDEF message"));
	CHECK(has("  The message is empty."));
	tag.ndef = (uint8_t *)three;
	tag.ndef_size = sizeof(three);
	fill(80);
	CHECK(has("  1. Text (en)"));
	CHECK(has("     Hello"));
	CHECK(has("  2. URI"));
	CHECK(has("     https://a.b"));
	CHECK(has("  3. MIME a/b"));
	/* The first bytes of a payload that is no text. */
	CHECK(has("     20 bytes: 00 01 02 03 04 05 06 07 08 09 0A 0B 0C 0D "
		  "0E 0F ..."));
	CHECK(!holds("damaged") && !holds("more records"));
	/* A message cut short keeps its whole records and says so. */
	tag.ndef_size = sizeof(three) - 4;
	fill(80);
	CHECK(has("     https://a.b"));
	CHECK(!has("  3. MIME a/b"));
	CHECK(holds("  The message is damaged: "));
	/* A text is wrapped to the width, never cut. */
	tag.ndef = (uint8_t *)hello;
	tag.ndef_size = sizeof(hello);
	fill(8);
	CHECK(has("     Hello"));
	tag.ndef = (uint8_t *)three;
	tag.ndef_size = sizeof(three);
	fill(5 + 20);
	CHECK(has("     20 bytes: 00 01 02 0"));
	CHECK(has("     3 04 05 06 07 08 09 "));
	CHECK(has("     0A 0B 0C 0D 0E 0F .."));
	CHECK(has("     ."));
}

static void test_open_and_sync(void)
{
	struct nfc_gpd_tagview view = {0};
	struct nfc_gpd_snapshot snapshot = {0};
	struct nfc_gpd_tag tags[2];

	reset();
	tag.ndef = (uint8_t *)hello;
	tag.ndef_size = sizeof(hello);
	tag.has_ndef = true;
	nfc_gpd_tagview_close(&view);
	CHECK(!view.open);
	nfc_gpd_tagview_sync(&view, &snapshot);
	CHECK(nfc_gpd_tagview_open(&view, &tag));
	CHECK(view.open && view.tag.id == 4);
	/* The view has its own copy. */
	CHECK(view.tag.ndef != tag.ndef);
	CHECK(memcmp(view.tag.ndef, hello, sizeof(hello)) == 0);
	/* A snapshot that still holds the tag says what became of it. */
	tags[0] = tag;
	tags[0].id = 3;
	tags[1] = tag;
	tags[1].left = 99;
	snapshot.tags = tags;
	snapshot.tag_count = 2;
	view.scroll = 1;
	nfc_gpd_tagview_sync(&view, &snapshot);
	CHECK(view.open && view.tag.left == 99 && view.scroll == 1);
	CHECK(view.tag.ndef != hello);
	tags[1].ndef_size = 0;
	nfc_gpd_tagview_sync(&view, &snapshot);
	CHECK(view.tag.ndef_size == 0);
	/* Opening on another tag replaces the first. */
	CHECK(nfc_gpd_tagview_open(&view, &tags[0]));
	CHECK(view.tag.id == 3 && view.scroll == 0);
	/* A tag the daemon forgot closes the view. */
	snapshot.tags = &tags[1];
	snapshot.tag_count = 1;
	nfc_gpd_tagview_sync(&view, &snapshot);
	CHECK(!view.open);
}

static void test_scrolling(void)
{
	struct nfc_gpd_tagview view = {0};

	reset();
	tag.ndef = (uint8_t *)three;
	tag.ndef_size = sizeof(three);
	tag.has_ndef = true;
	CHECK(nfc_gpd_tagview_open(&view, &tag));
	fill(80);
	/* The lines of the panel are its rows on one column. */
	size_t rows = panel.count;
	CHECK(rows > 12);
	/* Everything fits: nothing scrolls. */
	CHECK(nfc_gpd_tagview_key(&view, KEY_DOWN, 80, (int)rows));
	CHECK(view.scroll == 0);
	CHECK(nfc_gpd_tagview_key(&view, KEY_DOWN, 80, 10));
	CHECK(nfc_gpd_tagview_key(&view, 'j', 80, 10));
	CHECK(view.scroll == 2);
	CHECK(nfc_gpd_tagview_key(&view, 'k', 80, 10));
	CHECK(nfc_gpd_tagview_key(&view, KEY_UP, 80, 10));
	CHECK(nfc_gpd_tagview_key(&view, KEY_UP, 80, 10));
	CHECK(view.scroll == 0);
	CHECK(nfc_gpd_tagview_key(&view, KEY_END, 80, 10));
	CHECK(view.scroll == rows - 10);
	CHECK(nfc_gpd_tagview_key(&view, KEY_PPAGE, 80, 10));
	CHECK(view.scroll == (rows - 10 > 9 ? rows - 19 : 0));
	CHECK(nfc_gpd_tagview_key(&view, KEY_NPAGE, 80, 10));
	CHECK(nfc_gpd_tagview_key(&view, KEY_NPAGE, 80, 10));
	CHECK(view.scroll == rows - 10);
	CHECK(nfc_gpd_tagview_key(&view, KEY_HOME, 80, 10));
	CHECK(view.scroll == 0);
	CHECK(!nfc_gpd_tagview_key(&view, 'x', 80, 10));
	nfc_gpd_tagview_wheel(&view, 80, 10, 3);
	CHECK(view.scroll == 3);
	nfc_gpd_tagview_wheel(&view, 80, 10, -5);
	CHECK(view.scroll == 0);
	nfc_gpd_tagview_wheel(&view, 80, 10, 500);
	CHECK(view.scroll == rows - 10);
	nfc_gpd_tagview_close(&view);
	CHECK(!view.open && view.scroll == 0);
}

int main(void)
{
	setenv("TZ", "UTC", 1);
	ctui_panel_init(&panel);
	test_tag_lines();
	test_message_lines();
	test_open_and_sync();
	test_scrolling();
	ctui_panel_free(&panel);
	if (failures)
		return 1;
	puts("tagview tests passed");
	return 0;
}
