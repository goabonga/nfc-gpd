/* SPDX-License-Identifier: MIT */
/* Copyright (c) 2026 Chris <goabonga@pm.me> */

#include "fixture.h"
#include "tagpage.h"
#include "tagtext.h"

#include <curses.h>

static const uint8_t hello[] = {0xd1, 0x01, 0x08, 'T', 0x02, 'e',
				'n',  'H',  'e',  'l', 'l',  'o'};
static const uint8_t two[] = {0x91, 0x01, 0x08, 'T', 0x02, 'e',	 'n',
			      'H',  'e',  'l',	'l', 'o',  0x51, 0x01,
			      0x04, 'U',  0x04, 'a', '.',  'b'};
static const uint8_t mime[] = {0xd2, 0x03, 0x01, 'a', '/', 'b', 0x00};

static struct nfc_gpd_tag tags[5];
static struct nfc_gpd_snapshot snapshot;

/* A snapshot of count tags numbered from first, on two readers. */
static void fill(size_t count, uint64_t first)
{
	memset(&snapshot, 0, sizeof(snapshot));
	memset(tags, 0, sizeof(tags));
	snapshot.has_devices = snapshot.has_tags = true;
	snapshot.device_count = 2;
	snprintf(snapshot.devices[0].name, sizeof(snapshot.devices[0].name),
		 "Reader A");
	snprintf(snapshot.devices[1].name, sizeof(snapshot.devices[1].name),
		 "Reader B");
	snapshot.devices[1].state = NFC_GPD_DEVICE_UNAVAILABLE;
	for (size_t i = 0; i < count; i++) {
		tags[i].id = first + i;
		tags[i].arrived = 3600.0 * (double)(i + 1) + 61;
		tags[i].left = 1;
		tags[i].uid[0] = (uint8_t)(first + i);
		tags[i].uid[1] = 0xab;
		tags[i].uid_size = 2;
		snprintf(tags[i].reader, sizeof(tags[i].reader), "Reader A");
		snprintf(tags[i].type, sizeof(tags[i].type), "Type %zu", i);
	}
	if (count) {
		tags[count - 1].left = 0;
		snapshot.devices[0].state = NFC_GPD_DEVICE_TAG;
		snapshot.devices[0].tag = tags[count - 1].id;
	}
	snapshot.tags = tags;
	snapshot.tag_count = count;
}

static const char *tag_cell(const struct nfc_gpd_tagpage *page, size_t row,
			    size_t column)
{
	return nfc_gpd_tagpage_tag_cell(page, row, column);
}

static void test_cells(void)
{
	struct nfc_gpd_tagpage page;

	nfc_gpd_tagpage_init(&page);
	CHECK(nfc_gpd_tagpage_selected(&page) == NULL);
	CHECK(strcmp(tag_cell(&page, 0, 0), "") == 0);
	CHECK(strcmp(nfc_gpd_tagpage_device_cell(&page, 0, 0), "") == 0);
	fill(3, 1);
	tags[2].ndef = (uint8_t *)hello;
	tags[2].ndef_size = sizeof(hello);
	tags[2].has_ndef = true;
	nfc_gpd_tagpage_update(&page, &snapshot);
	CHECK(page.tags.rows == 3 && page.devices.rows == 2);
	/* The latest tag comes first. */
	CHECK(strcmp(tag_cell(&page, 0, NFC_GPD_TAG_COL_TIME), "03:01:01") ==
	      0);
	CHECK(strcmp(tag_cell(&page, 0, NFC_GPD_TAG_COL_STATE), "present") ==
	      0);
	CHECK(strcmp(tag_cell(&page, 0, NFC_GPD_TAG_COL_TYPE), "Type 2") == 0);
	CHECK(strcmp(tag_cell(&page, 0, NFC_GPD_TAG_COL_UID), "03:AB") == 0);
	CHECK(strcmp(tag_cell(&page, 0, NFC_GPD_TAG_COL_NDEF), "Hello") == 0);
	CHECK(strcmp(tag_cell(&page, 0, NFC_GPD_TAG_COL_READER), "Reader A") ==
	      0);
	CHECK(strcmp(tag_cell(&page, 2, NFC_GPD_TAG_COL_TIME), "01:01:01") ==
	      0);
	CHECK(strcmp(tag_cell(&page, 2, NFC_GPD_TAG_COL_STATE), "left") == 0);
	CHECK(strcmp(tag_cell(&page, 2, NFC_GPD_TAG_COL_NDEF), "") == 0);
	CHECK(strcmp(tag_cell(&page, 3, NFC_GPD_TAG_COL_TYPE), "") == 0);
	/* A reader names the tag it holds. */
	CHECK(strcmp(nfc_gpd_tagpage_device_cell(&page, 0,
						 NFC_GPD_DEVICE_COL_NAME),
		     "Reader A") == 0);
	CHECK(strcmp(nfc_gpd_tagpage_device_cell(&page, 0,
						 NFC_GPD_DEVICE_COL_STATE),
		     "tag present") == 0);
	CHECK(strcmp(
		  nfc_gpd_tagpage_device_cell(&page, 0, NFC_GPD_DEVICE_COL_TAG),
		  "Type 2 03:AB") == 0);
	CHECK(strcmp(nfc_gpd_tagpage_device_cell(&page, 1,
						 NFC_GPD_DEVICE_COL_STATE),
		     "unavailable") == 0);
	CHECK(strcmp(
		  nfc_gpd_tagpage_device_cell(&page, 1, NFC_GPD_DEVICE_COL_TAG),
		  "") == 0);
	CHECK(strcmp(nfc_gpd_tagpage_device_cell(&page, 2, 0), "") == 0);
	/* A tag that gave no UID is named by its type alone. */
	tags[2].uid_size = 0;
	CHECK(strcmp(
		  nfc_gpd_tagpage_device_cell(&page, 0, NFC_GPD_DEVICE_COL_TAG),
		  "Type 2") == 0);
	CHECK(strcmp(nfc_gpd_device_state_name(NFC_GPD_DEVICE_EMPTY),
		     "empty") == 0);
	CHECK(strcmp(nfc_gpd_device_state_name(77), "unavailable") == 0);
}

static void test_summary(void)
{
	struct nfc_gpd_tag tag = {0};
	char text[64];

	CHECK(strcmp(nfc_gpd_tag_summary(&tag, text, sizeof(text)), "") == 0);
	tag.has_ndef = true;
	CHECK(strcmp(nfc_gpd_tag_summary(&tag, text, sizeof(text)),
		     "empty message") == 0);
	tag.ndef = (uint8_t *)hello;
	tag.ndef_size = sizeof(hello);
	CHECK(strcmp(nfc_gpd_tag_summary(&tag, text, sizeof(text)), "Hello") ==
	      0);
	tag.ndef = (uint8_t *)two;
	tag.ndef_size = sizeof(two);
	CHECK(strcmp(nfc_gpd_tag_summary(&tag, text, sizeof(text)),
		     "Hello (+1)") == 0);
	/* A message cut after its first record still shows it. */
	tag.ndef_size = sizeof(two) - 3;
	CHECK(strcmp(nfc_gpd_tag_summary(&tag, text, sizeof(text)),
		     "Hello (+0...)") == 0);
	tag.ndef_size = 3;
	CHECK(strcmp(nfc_gpd_tag_summary(&tag, text, sizeof(text)),
		     "damaged message") == 0);
	tag.ndef = (uint8_t *)mime;
	tag.ndef_size = sizeof(mime);
	CHECK(strcmp(nfc_gpd_tag_summary(&tag, text, sizeof(text)),
		     "MIME a/b") == 0);
	/* What does not fit is cut. */
	CHECK(strcmp(nfc_gpd_tag_summary(&tag, text, 5), "MIME") == 0);
}

static void test_selection(void)
{
	struct nfc_gpd_tagpage page;

	nfc_gpd_tagpage_init(&page);
	fill(0, 1);
	nfc_gpd_tagpage_update(&page, &snapshot);
	CHECK(nfc_gpd_tagpage_selected(&page) == NULL);
	CHECK(!nfc_gpd_tagpage_key(&page, KEY_DOWN, 10));
	/* On the latest tag, the selection goes to the tag that comes. */
	fill(2, 1);
	nfc_gpd_tagpage_update(&page, &snapshot);
	CHECK(nfc_gpd_tagpage_selected(&page)->id == 2);
	fill(3, 1);
	nfc_gpd_tagpage_update(&page, &snapshot);
	CHECK(nfc_gpd_tagpage_selected(&page)->id == 3);
	/* On another one, it stays with it. */
	CHECK(nfc_gpd_tagpage_key(&page, KEY_DOWN, 10));
	CHECK(nfc_gpd_tagpage_selected(&page)->id == 2);
	fill(5, 1);
	nfc_gpd_tagpage_update(&page, &snapshot);
	CHECK(nfc_gpd_tagpage_selected(&page)->id == 2);
	CHECK(page.tags.selected == 3);
	/* Its tag forgotten, it goes to the one before, or to the oldest. */
	fill(3, 3);
	nfc_gpd_tagpage_update(&page, &snapshot);
	CHECK(nfc_gpd_tagpage_selected(&page)->id == 3);
	CHECK(nfc_gpd_tagpage_key(&page, KEY_UP, 10));
	CHECK(nfc_gpd_tagpage_selected(&page)->id == 4);
	fill(2, 6);
	nfc_gpd_tagpage_update(&page, &snapshot);
	CHECK(nfc_gpd_tagpage_selected(&page)->id == 6);
	fill(0, 1);
	nfc_gpd_tagpage_update(&page, &snapshot);
	CHECK(nfc_gpd_tagpage_selected(&page) == NULL);
	/* The keys of a table move it; Home goes back to the latest. */
	fill(5, 1);
	nfc_gpd_tagpage_update(&page, &snapshot);
	CHECK(nfc_gpd_tagpage_key(&page, KEY_END, 10));
	CHECK(nfc_gpd_tagpage_selected(&page)->id == 1);
	CHECK(nfc_gpd_tagpage_key(&page, 'k', 10));
	CHECK(nfc_gpd_tagpage_selected(&page)->id == 2);
	CHECK(nfc_gpd_tagpage_key(&page, KEY_HOME, 10));
	CHECK(nfc_gpd_tagpage_selected(&page)->id == 5);
	CHECK(!nfc_gpd_tagpage_key(&page, 'x', 10));
}

static void test_mouse_and_rows(void)
{
	struct nfc_gpd_tagpage page;

	nfc_gpd_tagpage_init(&page);
	fill(5, 1);
	nfc_gpd_tagpage_update(&page, &snapshot);
	/* A press on a row selects it; on the titles it does nothing. */
	CHECK(nfc_gpd_tagpage_press(&page, 80, 10, 3, 5));
	CHECK(nfc_gpd_tagpage_selected(&page)->id == 3);
	CHECK(!nfc_gpd_tagpage_press(&page, 80, 10, 0, 5));
	CHECK(nfc_gpd_tagpage_selected(&page)->id == 3);
	CHECK(page.tags.sort_col == -1);
	/* The wheel scrolls without selecting. */
	nfc_gpd_tagpage_wheel(&page, 3, 2);
	CHECK(page.tags.first == 2);
	CHECK(nfc_gpd_tagpage_selected(&page)->id == 3);
	/* The readers take their titles and a row each, five at most,
	 * and leave room for the tags. */
	CHECK(nfc_gpd_tagpage_device_rows(&page, 22) == 3);
	snapshot.device_count = 9;
	nfc_gpd_tagpage_update(&page, &snapshot);
	CHECK(nfc_gpd_tagpage_device_rows(&page, 22) ==
	      NFC_GPD_DEVICE_ROWS_MAX);
	CHECK(nfc_gpd_tagpage_device_rows(&page, 7) == 3);
	CHECK(nfc_gpd_tagpage_device_rows(&page, 6) == 2);
	CHECK(nfc_gpd_tagpage_device_rows(&page, 5) == 0);
}

int main(void)
{
	/* The times of the tags are shown in the time of the place. */
	setenv("TZ", "UTC", 1);
	test_cells();
	test_summary();
	test_selection();
	test_mouse_and_rows();
	if (failures)
		return 1;
	puts("tagpage tests passed");
	return 0;
}
