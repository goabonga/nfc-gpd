/* SPDX-License-Identifier: MIT */
/* Copyright (c) 2026 Chris <goabonga@pm.me> */

#include "feed.h"
#include "fixture.h"
#include "session.h"

#include <errno.h>

#define CLASSIC "3B8F8001804F0CA000000306030001000000006A"
#define ULTRALIGHT "3B8F8001804F0CA0000003060300030000000068"
#define DESFIRE "3B8180018080"
/* The pages of a Type 2 tag holding the text "Hello", and that message. */
#define PAGES                                                                  \
	"04A1B29FC3D4E5F644480000E1100600"                                     \
	"030CD101085402656E48656C6C6FFE00"                                     \
	"00000000000000000000000000000000"                                     \
	"00000000000000000000000000000000"
#define HELLO "D101085402656E48656C6C6F"

static struct nfc_gpd_backend backend;
static struct nfc_gpd_scan scan;

static void start(const char *text)
{
	char path[4096];

	fixture_put("feed", text);
	snprintf(path, sizeof(path), "%s/feed", fixture_root);
	CHECK(nfc_gpd_feed_open(&backend, path) == 0);
	backend.scan(backend.state, &scan);
}

static void feed(const char *text)
{
	fixture_put("feed", text);
	backend.scan(backend.state, &scan);
}

static void test_readers(void)
{
	start("# nothing yet\n\n");
	CHECK(scan.count == 0 && scan.service[0] == '\0');
	feed("reader Reader A\nreader Reader B 00 00\r\n");
	CHECK(scan.count == 2);
	CHECK(strcmp(scan.seen[0].name, "Reader A") == 0);
	CHECK(strcmp(scan.seen[1].name, "Reader B 00 00") == 0);
	CHECK(scan.seen[0].state == NFC_GPD_DEVICE_EMPTY);
	CHECK(scan.seen[0].events == 0 && scan.seen[0].atr_size == 0);
	/* A tag comes on the second reader, stays, is changed, leaves. */
	feed("reader Reader A\nreader Reader B 00 00\n"
	     "tag " CLASSIC " DEADBEEF\n");
	CHECK(scan.seen[0].state == NFC_GPD_DEVICE_EMPTY);
	CHECK(scan.seen[1].state == NFC_GPD_DEVICE_TAG);
	CHECK(scan.seen[1].events == 1 && scan.seen[1].atr_size == 20);
	CHECK(scan.seen[1].atr[0] == 0x3b && scan.seen[1].atr[19] == 0x6a);
	backend.scan(backend.state, &scan);
	CHECK(scan.seen[1].events == 1);
	feed("reader Reader A\nreader Reader B 00 00\n"
	     "tag " CLASSIC " 01020304\n");
	CHECK(scan.seen[1].events == 2);
	feed("reader Reader A\nreader Reader B 00 00\n");
	CHECK(scan.seen[1].state == NFC_GPD_DEVICE_EMPTY);
	CHECK(scan.seen[1].events == 3 && scan.seen[1].atr_size == 0);
	/* The first reader is unplugged; the other keeps its count. */
	feed("reader Reader B 00 00\n");
	CHECK(scan.count == 1 && scan.seen[0].events == 3);
	CHECK(strcmp(scan.seen[0].name, "Reader B 00 00") == 0);
	/* The service goes: so do the readers. */
	feed("service pcscd is not there\nreader Reader B 00 00\n");
	CHECK(scan.count == 0);
	CHECK(strcmp(scan.service, "pcscd is not there") == 0);
	feed("reader Reader B 00 00\n");
	CHECK(scan.count == 1 && scan.seen[0].events == 0);
	backend.free(backend.state);
}

static void test_odd_files(void)
{
	char many[64 * (NFC_GPD_DEVICES_MAX + 4)] = "";
	char path[4096];

	/* What is not understood is skipped, a tag without a reader too. */
	start("tag " CLASSIC " DEADBEEF\nreader\nnonsense here\n"
	      "reader A\ntag zz\n");
	CHECK(scan.count == 1 && scan.service[0] == '\0');
	CHECK(scan.seen[0].state == NFC_GPD_DEVICE_EMPTY);
	feed("reader A\ntag " CLASSIC "\ntag " CLASSIC " DEADBEEF\n");
	CHECK(scan.seen[0].state == NFC_GPD_DEVICE_TAG);
	/* An answer to reset or a UID longer than any. */
	feed("reader A\ntag " CLASSIC CLASSIC " DEADBEEF\n");
	CHECK(scan.seen[0].state == NFC_GPD_DEVICE_EMPTY);
	feed("reader A\ntag " CLASSIC " " CLASSIC "\n");
	CHECK(scan.seen[0].state == NFC_GPD_DEVICE_EMPTY);
	/* More readers than are followed. */
	for (int i = 0; i < NFC_GPD_DEVICES_MAX + 4; i++)
		snprintf(many + strlen(many), sizeof(many) - strlen(many),
			 "reader Reader %d\n", i);
	feed("");
	feed(many);
	CHECK(scan.count == NFC_GPD_DEVICES_MAX);
	/* The file goes away. */
	snprintf(path, sizeof(path), "%s/feed", fixture_root);
	CHECK(remove(path) == 0);
	backend.scan(backend.state, &scan);
	CHECK(scan.count == 0);
	CHECK(strstr(scan.service, "the feed cannot be read: "));
	backend.free(backend.state);
}

static void test_tags(void)
{
	static const uint8_t get_uid[] = {0xff, 0xca, 0x00, 0x00, 0x00};
	static const uint8_t read_page[] = {0xff, 0xb0, 0x00, 0x04, 0x10};
	uint8_t answer[NFC_GPD_ANSWER_MAX];
	size_t size = 0;

	start("reader A\ntag " CLASSIC " DEADBEEF\nreader B\n"
	      "reader C\ntag " CLASSIC " 01 busy\n"
	      "reader D\ntag " CLASSIC " 02 silent\n");
	CHECK(scan.count == 4);
	/* Nothing answers before a tag is opened, nor on an empty reader. */
	CHECK(backend.transmit(backend.state, get_uid, 5, answer, &size) ==
	      EIO);
	CHECK(backend.open(backend.state, "B") == ENODEV);
	CHECK(backend.open(backend.state, "Z") == ENODEV);
	CHECK(backend.open(backend.state, "C") == EBUSY);
	CHECK(backend.open(backend.state, "A") == 0);
	CHECK(backend.transmit(backend.state, get_uid, 5, answer, &size) == 0);
	CHECK(size == 6 && answer[0] == 0xde && answer[4] == 0x90);
	/* A tag that is no Type 2 tag has no page to give. */
	CHECK(backend.transmit(backend.state, read_page, 5, answer, &size) ==
	      0);
	CHECK(size == 2 && answer[0] == 0x6a);
	CHECK(backend.transmit(backend.state, get_uid, 4, answer, &size) == 0);
	CHECK(size == 2 && answer[0] == 0x67);
	backend.close(backend.state);
	CHECK(backend.transmit(backend.state, get_uid, 5, answer, &size) ==
	      EIO);
	CHECK(backend.open(backend.state, "D") == 0);
	CHECK(backend.transmit(backend.state, get_uid, 5, answer, &size) ==
	      EIO);
	backend.close(backend.state);
	backend.free(backend.state);
}

/* The session reads the tags of a feed as it reads real ones. */
static void test_through_a_session(void)
{
	static struct nfc_gpd_session session;
	const struct nfc_gpd_tag *tag;

	start("reader A\ntag " ULTRALIGHT " 04A1B2C3D4E5F6 type2 " PAGES "\n"
	      "reader B\ntag " DESFIRE " 08112233 type4 " HELLO "\n"
	      "reader C\ntag " DESFIRE " 08112234 type4\n"
	      "reader D\ntag " CLASSIC " 01 busy\n"
	      "reader E\ntag " ULTRALIGHT " 02 silent\n");
	nfc_gpd_session_init(&session, NULL);
	CHECK(nfc_gpd_session_update(&session, &backend, 1));
	CHECK(session.tag_count == 5);
	tag = &session.tags[0];
	CHECK(strcmp(tag->type, "MIFARE Ultralight or NTAG") == 0);
	CHECK(tag->uid_size == 7 && tag->read == NFC_GPD_READ_DONE);
	CHECK(tag->capacity == 48 && tag->memory_size == 64);
	CHECK(tag->has_ndef && tag->ndef_size == 12);
	CHECK(tag->ndef && tag->ndef[3] == 'T');
	tag = &session.tags[1];
	CHECK(strcmp(tag->type, "ISO 14443-4 card") == 0);
	CHECK(tag->uid_size == 4 && tag->read == NFC_GPD_READ_DONE);
	CHECK(tag->has_ndef && tag->ndef_size == 12);
	CHECK(tag->memory_size == 15 + 2 + 12);
	tag = &session.tags[2];
	CHECK(tag->read == NFC_GPD_READ_DONE);
	CHECK(tag->has_ndef && tag->ndef_size == 0);
	CHECK(session.tags[3].read == NFC_GPD_READ_FAILED);
	CHECK(session.tags[3].uid_size == 0);
	CHECK(session.tags[4].read == NFC_GPD_READ_FAILED);
	/* The busy tag is released. */
	feed("reader A\ntag " ULTRALIGHT " 04A1B2C3D4E5F6 type2 " PAGES "\n"
	     "reader D\ntag " CLASSIC " 01\n");
	CHECK(nfc_gpd_session_update(&session, &backend, 2));
	CHECK(session.slot_count == 2 && session.tag_count == 6);
	CHECK(session.tags[0].left == 0 && session.tags[1].left == 2);
	CHECK(session.tags[3].left == 2);
	CHECK(session.tags[5].uid_size == 1 && session.tags[5].uid[0] == 1);
	nfc_gpd_session_free(&session);
	backend.free(backend.state);
}

int main(void)
{
	fixture_init();
	test_readers();
	test_odd_files();
	test_tags();
	test_through_a_session();
	fixture_free();
	if (failures)
		return 1;
	puts("feed tests passed");
	return 0;
}
