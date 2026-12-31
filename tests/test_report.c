/* SPDX-License-Identifier: MIT */
/* Copyright (c) 2026 Chris <goabonga@pm.me> */

#include "fixture.h"
#include "report.h"

static const uint8_t hello[] = {0xd1, 0x01, 0x08, 'T', 0x02, 'e',
				'n',  'H',  'e',  'l', 'l',  'o'};

static char text[4096];

/* What a snapshot prints. */
static const char *printed(const struct nfc_gpd_snapshot *snapshot)
{
	FILE *out = tmpfile();
	size_t n = 0;

	if (!out) {
		perror("tmpfile");
		exit(1);
	}
	nfc_gpd_report_print(snapshot, out);
	if (fseek(out, 0, SEEK_SET) == 0)
		n = fread(text, 1, sizeof(text) - 1, out);
	text[n] = '\0';
	fclose(out);
	return text;
}

static void test_nothing(void)
{
	struct nfc_gpd_snapshot snapshot = {0};

	CHECK(strcmp(printed(&snapshot), "Readers: 0\nTags: 0\n") == 0);
	snprintf(snapshot.service, sizeof(snapshot.service), "no pcscd");
	CHECK(strcmp(printed(&snapshot),
		     "nfc-daemon cannot look for readers: no pcscd\n"
		     "Readers: 0\nTags: 0\n") == 0);
}

static void test_readers_and_tags(void)
{
	struct nfc_gpd_snapshot snapshot = {0};
	struct nfc_gpd_tag tags[2];

	memset(tags, 0, sizeof(tags));
	snapshot.device_count = 2;
	snprintf(snapshot.devices[0].name, sizeof(snapshot.devices[0].name),
		 "Reader A");
	snapshot.devices[0].state = NFC_GPD_DEVICE_TAG;
	snprintf(snapshot.devices[1].name, sizeof(snapshot.devices[1].name),
		 "Reader B");
	tags[0].id = 1;
	tags[0].arrived = 3661;
	tags[0].left = 3662;
	snprintf(tags[0].type, sizeof(tags[0].type), "MIFARE Classic 1K");
	snprintf(tags[0].reader, sizeof(tags[0].reader), "Reader B");
	tags[1].id = 2;
	tags[1].arrived = 7322;
	tags[1].uid[0] = 0x04;
	tags[1].uid[1] = 0xab;
	tags[1].uid_size = 2;
	tags[1].has_ndef = true;
	tags[1].ndef = (uint8_t *)hello;
	tags[1].ndef_size = sizeof(hello);
	snprintf(tags[1].type, sizeof(tags[1].type), "NTAG");
	snprintf(tags[1].reader, sizeof(tags[1].reader), "Reader A");
	snapshot.tags = tags;
	snapshot.tag_count = 2;
	/* The latest tag first; what is not known is left out. */
	CHECK(strcmp(printed(&snapshot),
		     "Readers: 2\n"
		     "  Reader A: tag present\n"
		     "  Reader B: empty\n"
		     "Tags: 2\n"
		     "  02:02:02  present  NTAG  04:AB  on Reader A  NDEF: "
		     "Hello\n"
		     "  01:01:01  left     MIFARE Classic 1K  on Reader B\n") ==
	      0);
}

static void test_control_bytes_are_not_printed(void)
{
	struct nfc_gpd_snapshot snapshot = {0};
	struct nfc_gpd_tag tag = {0};

	snprintf(snapshot.service, sizeof(snapshot.service), "a\x1b[2Jb");
	snapshot.device_count = 1;
	snprintf(snapshot.devices[0].name, sizeof(snapshot.devices[0].name),
		 "R\x07\n\x7f");
	snprintf(tag.type, sizeof(tag.type), "T\x1b");
	snprintf(tag.reader, sizeof(tag.reader), "R\r");
	snapshot.tags = &tag;
	snapshot.tag_count = 1;
	printed(&snapshot);
	CHECK(strstr(text, "readers: a?[2Jb\n"));
	CHECK(strstr(text, "  R???: empty\n"));
	CHECK(strstr(text, "  T?  on R?\n"));
	for (const char *c = text; *c; c++)
		CHECK(*c == '\n' || ((unsigned char)*c >= 0x20 && *c != 0x7f));
}

static void test_absent_daemon(void)
{
	FILE *out = tmpfile(), *err = tmpfile();
	char message[512] = "";

	if (!out || !err) {
		perror("tmpfile");
		exit(1);
	}
	CHECK(nfc_gpd_report("/nonexistent/nfc-daemon.sock", out, err) == 1);
	CHECK(ftell(out) == 0);
	if (fseek(err, 0, SEEK_SET) == 0 &&
	    !fgets(message, sizeof(message), err))
		message[0] = '\0';
	CHECK(strcmp(message, "nfc: nfc-daemon does not answer on "
			      "/nonexistent/nfc-daemon.sock: No such file or "
			      "directory\n") == 0);
	fclose(out);
	fclose(err);
}

int main(void)
{
	setenv("TZ", "UTC", 1);
	test_nothing();
	test_readers_and_tags();
	test_control_bytes_are_not_printed();
	test_absent_daemon();
	if (failures)
		return 1;
	puts("report tests passed");
	return 0;
}
