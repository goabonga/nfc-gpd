/* SPDX-License-Identifier: MIT */
/* Copyright (c) 2026 Chris <goabonga@pm.me> */

#include "fixture.h"
#include "session.h"

#include <errno.h>

/* A backend that shows what the test puts in scan. */
struct fake {
	struct nfc_gpd_scan scan;
	/* What opening a tag answers, and how often it was asked. */
	int open_error;
	int opens, closes, commands;
	char opened[NFC_GPD_NAME_MAX];
};

static const uint8_t classic[] = {0x3b, 0x8f, 0x80, 0x01, 0x80, 0x4f, 0x0c,
				  0xa0, 0x00, 0x00, 0x03, 0x06, 0x03, 0x00,
				  0x01, 0x00, 0x00, 0x00, 0x00, 0x6a};
static const uint8_t contact[] = {0x3b, 0x95, 0x13, 0x81, 0x01, 0x80,
				  0x73, 0xff, 0x01, 0x00, 0x0b};

static void fake_scan(void *state, struct nfc_gpd_scan *out)
{
	*out = ((struct fake *)state)->scan;
}

static int fake_open(void *state, const char *reader)
{
	struct fake *fake = state;

	fake->opens++;
	snprintf(fake->opened, sizeof(fake->opened), "%s", reader);
	return fake->open_error;
}

static void fake_close(void *state)
{
	((struct fake *)state)->closes++;
}

/* Every tag answers its UID and nothing else. */
static int fake_transmit(void *state, const uint8_t *command, size_t length,
			 uint8_t *answer, size_t *size)
{
	static const uint8_t uid[] = {0xde, 0xad, 0xbe, 0xef, 0x90, 0x00};
	struct fake *fake = state;

	(void)length;
	fake->commands++;
	if (command[1] != 0xca)
		return EIO;
	memcpy(answer, uid, sizeof(uid));
	*size = sizeof(uid);
	return 0;
}

static struct fake fake;
static struct nfc_gpd_session session;
static const struct nfc_gpd_backend backend = {
    &fake, fake_scan, fake_open, fake_transmit, fake_close, NULL};

/* Shows a reader named name, empty or holding a card with that answer. */
static void show(size_t index, const char *name, const uint8_t *atr,
		 size_t atr_size, uint32_t events)
{
	struct nfc_gpd_seen *seen = &fake.scan.seen[index];

	memset(seen, 0, sizeof(*seen));
	snprintf(seen->name, sizeof(seen->name), "%s", name);
	seen->state = atr ? NFC_GPD_DEVICE_TAG : NFC_GPD_DEVICE_EMPTY;
	if (atr)
		memcpy(seen->atr, atr, atr_size);
	seen->atr_size = atr ? atr_size : 0;
	seen->events = events;
	if (fake.scan.count <= index)
		fake.scan.count = index + 1;
}

static void reset(FILE *log)
{
	memset(&fake, 0, sizeof(fake));
	nfc_gpd_session_init(&session, log);
}

static void test_readers_come_and_go(void)
{
	char text[1024] = "";
	FILE *log = tmpfile();

	CHECK(log != NULL);
	reset(log);
	/* The service is down, then up without a reader. */
	snprintf(fake.scan.service, sizeof(fake.scan.service), "no service");
	CHECK(nfc_gpd_session_update(&session, &backend, 1));
	CHECK(strcmp(session.service, "no service") == 0);
	CHECK(!nfc_gpd_session_update(&session, &backend, 2));
	fake.scan.service[0] = '\0';
	CHECK(nfc_gpd_session_update(&session, &backend, 3));
	CHECK(session.service[0] == '\0' && session.slot_count == 0);
	/* A reader is plugged in, then another, then the first one goes. */
	show(0, "Reader A", NULL, 0, 0);
	CHECK(nfc_gpd_session_update(&session, &backend, 4));
	CHECK(session.slot_count == 1 && session.tag_count == 0);
	CHECK(!nfc_gpd_session_update(&session, &backend, 5));
	show(1, "Reader B", NULL, 0, 0);
	CHECK(nfc_gpd_session_update(&session, &backend, 6));
	CHECK(session.slot_count == 2);
	show(0, "Reader B", NULL, 0, 0);
	fake.scan.count = 1;
	CHECK(nfc_gpd_session_update(&session, &backend, 7));
	CHECK(session.slot_count == 1);
	CHECK(strcmp(session.slots[0].seen.name, "Reader B") == 0);
	CHECK(!nfc_gpd_session_update(&session, &backend, 8));
	/* A reader that stops saying what it holds. */
	fake.scan.seen[0].state = NFC_GPD_DEVICE_UNAVAILABLE;
	CHECK(nfc_gpd_session_update(&session, &backend, 9));
	CHECK(session.slots[0].seen.state == NFC_GPD_DEVICE_UNAVAILABLE);
	nfc_gpd_session_free(&session);
	if (log) {
		CHECK(fseek(log, 0, SEEK_SET) == 0);
		CHECK(fread(text, 1, sizeof(text) - 1, log) > 0);
		fclose(log);
	}
	CHECK(strstr(text, "cannot look for readers: no service\n"));
	CHECK(strstr(text, "looking for readers: ready\n"));
	CHECK(strstr(text, "reader found: Reader A\n"));
	CHECK(strstr(text, "reader found: Reader B\n"));
	CHECK(strstr(text, "reader gone: Reader A\n"));
	CHECK(!strstr(text, "reader gone: Reader B"));
}

static void test_tags_come_and_go(void)
{
	char text[1024] = "";
	FILE *log = tmpfile();
	const struct nfc_gpd_tag *tag;

	CHECK(log != NULL);
	reset(log);
	show(0, "Reader A", NULL, 0, 0);
	CHECK(nfc_gpd_session_update(&session, &backend, 10));
	/* A tag is put on the reader: it is read once. */
	show(0, "Reader A", classic, sizeof(classic), 1);
	CHECK(nfc_gpd_session_update(&session, &backend, 11));
	CHECK(session.tag_count == 1 && session.slots[0].tag == 1);
	tag = &session.tags[0];
	CHECK(tag->id == 1 && tag->arrived == 11 && tag->left == 0);
	CHECK(strcmp(tag->reader, "Reader A") == 0);
	CHECK(strcmp(tag->type, "MIFARE Classic 1K") == 0);
	CHECK(tag->atr_size == sizeof(classic));
	CHECK(tag->uid_size == 4 && tag->uid[0] == 0xde);
	CHECK(fake.opens == 1 && fake.closes == 1 && fake.commands == 1);
	CHECK(strcmp(fake.opened, "Reader A") == 0);
	CHECK(!nfc_gpd_session_update(&session, &backend, 12));
	CHECK(fake.opens == 1 && session.tag_count == 1);
	/* It is swapped for another between two looks. */
	show(0, "Reader A", classic, sizeof(classic), 3);
	CHECK(nfc_gpd_session_update(&session, &backend, 13));
	CHECK(session.tag_count == 2 && session.slots[0].tag == 2);
	CHECK(session.tags[0].left == 13 && session.tags[1].arrived == 13);
	CHECK(fake.opens == 2);
	/* It is taken off. */
	show(0, "Reader A", NULL, 0, 4);
	CHECK(nfc_gpd_session_update(&session, &backend, 14));
	CHECK(session.slots[0].tag == 0 && session.tags[1].left == 14);
	CHECK(session.tags[0].left == 13);
	/* A reader unplugged with a tag on it. */
	show(0, "Reader A", classic, sizeof(classic), 5);
	CHECK(nfc_gpd_session_update(&session, &backend, 15));
	CHECK(session.tag_count == 3 && session.tags[2].left == 0);
	fake.scan.count = 0;
	CHECK(nfc_gpd_session_update(&session, &backend, 16));
	CHECK(session.slot_count == 0 && session.tags[2].left == 16);
	nfc_gpd_session_free(&session);
	/* Nothing of a tag was reported. */
	if (log) {
		CHECK(fseek(log, 0, SEEK_SET) == 0);
		CHECK(fread(text, 1, sizeof(text) - 1, log) > 0);
		fclose(log);
	}
	CHECK(strstr(text, "reader found: Reader A\n"));
	CHECK(!strstr(text, "DEAD") && !strstr(text, "dead") &&
	      !strstr(text, "MIFARE") && !strstr(text, "3B"));
}

static void test_tags_that_do_not_answer(void)
{
	reset(NULL);
	/* Another program holds the reader: the tag is tried again at each
	 * look, three more times. */
	fake.open_error = EBUSY;
	show(0, "Reader A", classic, sizeof(classic), 1);
	CHECK(nfc_gpd_session_update(&session, &backend, 1));
	CHECK(session.tags[0].read == NFC_GPD_READ_FAILED);
	CHECK(session.tags[0].uid_size == 0 && fake.closes == 0);
	for (int i = 0; i < NFC_GPD_READ_RETRIES; i++)
		CHECK(nfc_gpd_session_update(&session, &backend, 2));
	CHECK(fake.opens == 1 + NFC_GPD_READ_RETRIES);
	CHECK(!nfc_gpd_session_update(&session, &backend, 3));
	CHECK(fake.opens == 1 + NFC_GPD_READ_RETRIES);
	CHECK(session.tag_count == 1 && session.tags[0].arrived == 1);
	nfc_gpd_session_free(&session);

	/* The reader is released before the last try. */
	reset(NULL);
	fake.open_error = EBUSY;
	show(0, "Reader A", classic, sizeof(classic), 1);
	CHECK(nfc_gpd_session_update(&session, &backend, 1));
	fake.open_error = 0;
	CHECK(nfc_gpd_session_update(&session, &backend, 2));
	CHECK(session.tags[0].read == NFC_GPD_READ_NONE);
	CHECK(session.tags[0].uid_size == 4 && session.tag_count == 1);
	CHECK(!nfc_gpd_session_update(&session, &backend, 3));
	nfc_gpd_session_free(&session);

	/* A card with contacts is noted and never opened. */
	reset(NULL);
	show(0, "Reader A", contact, sizeof(contact), 1);
	CHECK(nfc_gpd_session_update(&session, &backend, 1));
	CHECK(session.tag_count == 1 && fake.opens == 0);
	CHECK(session.tags[0].family == NFC_GPD_TAG_CONTACT);
	CHECK(session.tags[0].read == NFC_GPD_READ_NONE);
	CHECK(!nfc_gpd_session_update(&session, &backend, 2));
	nfc_gpd_session_free(&session);
}

static void test_history(void)
{
	reset(NULL);
	/* Two readers; tags come and go on the first, one stays on the
	 * second. */
	show(0, "Reader A", NULL, 0, 0);
	show(1, "Reader B", classic, sizeof(classic), 1);
	CHECK(nfc_gpd_session_update(&session, &backend, 99));
	for (uint32_t i = 0; i < NFC_GPD_TAGS_MAX + 5; i++) {
		show(0, "Reader A", classic, sizeof(classic), 2 * i + 1);
		CHECK(nfc_gpd_session_update(&session, &backend, 100 + i));
	}
	CHECK(session.tag_count == NFC_GPD_TAGS_MAX);
	CHECK(session.last_id == NFC_GPD_TAGS_MAX + 6);
	/* The tag that stays is kept, the oldest that left are not. */
	CHECK(session.tags[0].id == 1 && session.tags[0].left == 0);
	CHECK(strcmp(session.tags[0].reader, "Reader B") == 0);
	CHECK(session.tags[1].id == 8);
	CHECK(session.tags[NFC_GPD_TAGS_MAX - 1].id == NFC_GPD_TAGS_MAX + 6);
	CHECK(session.slots[1].tag == 1);
	/* Forgetting drops the tags that left, and only them. */
	CHECK(nfc_gpd_session_forget(&session) == NFC_GPD_TAGS_MAX - 2);
	CHECK(session.tag_count == 2);
	CHECK(session.tags[0].id == 1);
	CHECK(session.tags[1].id == NFC_GPD_TAGS_MAX + 6);
	CHECK(nfc_gpd_session_forget(&session) == 0);
	/* The tags that come next are numbered after those forgotten. */
	show(0, "Reader A", NULL, 0, 999);
	CHECK(nfc_gpd_session_update(&session, &backend, 300));
	show(0, "Reader A", classic, sizeof(classic), 1000);
	CHECK(nfc_gpd_session_update(&session, &backend, 301));
	CHECK(session.tags[2].id == NFC_GPD_TAGS_MAX + 7);
	nfc_gpd_session_free(&session);
	CHECK(session.tag_count == 0);
}

static void test_snapshot(void)
{
	struct nfc_gpd_snapshot got;
	struct nfc_gpd_wire w;

	reset(NULL);
	nfc_gpd_wire_init(&w);
	nfc_gpd_put_str(&w, "what was there before");
	snprintf(fake.scan.service, sizeof(fake.scan.service), "no service");
	CHECK(nfc_gpd_session_update(&session, &backend, 1));
	nfc_gpd_session_snapshot(&session, 2, &w);
	CHECK(nfc_gpd_snapshot_decode(&got, w.data, w.size));
	CHECK(got.time == 2 && strcmp(got.service, "no service") == 0);
	CHECK(got.has_devices && got.device_count == 0);
	CHECK(got.has_tags && got.tag_count == 0);
	nfc_gpd_snapshot_free(&got);

	fake.scan.service[0] = '\0';
	show(0, "Reader A", classic, sizeof(classic), 1);
	show(1, "Reader B", NULL, 0, 0);
	CHECK(nfc_gpd_session_update(&session, &backend, 3));
	nfc_gpd_session_snapshot(&session, 4, &w);
	CHECK(nfc_gpd_snapshot_decode(&got, w.data, w.size));
	CHECK(got.service[0] == '\0' && got.device_count == 2);
	CHECK(strcmp(got.devices[0].name, "Reader A") == 0);
	CHECK(got.devices[0].state == NFC_GPD_DEVICE_TAG);
	CHECK(got.devices[0].tag == 1 && got.devices[1].tag == 0);
	CHECK(got.devices[1].state == NFC_GPD_DEVICE_EMPTY);
	CHECK(got.tag_count == 1 && got.tags[0].id == 1);
	CHECK(got.tags[0].arrived == 3 && got.tags[0].uid_size == 4);
	nfc_gpd_snapshot_free(&got);
	/* The session still owns its tags. */
	CHECK(session.tag_count == 1 && session.tags[0].uid_size == 4);
	nfc_gpd_wire_free(&w);
	nfc_gpd_session_free(&session);
}

int main(void)
{
	test_readers_come_and_go();
	test_tags_come_and_go();
	test_tags_that_do_not_answer();
	test_history();
	test_snapshot();
	if (failures)
		return 1;
	puts("session tests passed");
	return 0;
}
