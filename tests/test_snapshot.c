/* SPDX-License-Identifier: MIT */
/* Copyright (c) 2026 Chris <goabonga@pm.me> */

#include "fixture.h"
#include "snapshot.h"

static const uint8_t hello[] = {0xd1, 0x01, 0x08, 'T', 0x02, 'e',
				'n',  'H',  'e',  'l', 'l',  'o'};

/* A snapshot of two readers and two tags, one of them gone. */
static void fill(struct nfc_gpd_snapshot *snapshot, struct nfc_gpd_tag tags[2])
{
	static const uint8_t atr[] = {0x3b, 0x81, 0x80, 0x01, 0x80, 0x80};
	static const uint8_t uid[] = {0x04, 0xa1, 0xb2, 0xc3};
	static const uint8_t memory[] = {1, 2, 3, 4, 5};

	memset(snapshot, 0, sizeof(*snapshot));
	memset(tags, 0, 2 * sizeof(*tags));
	snapshot->time = 1700000000.5;
	snapshot->has_devices = snapshot->has_tags = true;
	snapshot->device_count = 2;
	snprintf(snapshot->devices[0].name, sizeof(snapshot->devices[0].name),
		 "Reader A");
	snapshot->devices[0].state = NFC_GPD_DEVICE_TAG;
	snapshot->devices[0].tag = 2;
	snprintf(snapshot->devices[1].name, sizeof(snapshot->devices[1].name),
		 "Reader B");
	snapshot->devices[1].state = NFC_GPD_DEVICE_UNAVAILABLE;
	tags[0].id = 1;
	tags[0].arrived = 10;
	tags[0].left = 12;
	snprintf(tags[0].reader, sizeof(tags[0].reader), "Reader A");
	snprintf(tags[0].type, sizeof(tags[0].type), "MIFARE Classic 1K");
	snprintf(tags[0].technology, sizeof(tags[0].technology),
		 "ISO 14443 Type A");
	tags[0].family = NFC_GPD_TAG_CLASSIC;
	tags[1].id = 2;
	tags[1].arrived = 20;
	snprintf(tags[1].reader, sizeof(tags[1].reader), "Reader A");
	memcpy(tags[1].atr, atr, sizeof(atr));
	tags[1].atr_size = sizeof(atr);
	memcpy(tags[1].uid, uid, sizeof(uid));
	tags[1].uid_size = sizeof(uid);
	tags[1].family = NFC_GPD_TAG_TYPE2;
	tags[1].read = NFC_GPD_READ_DONE;
	tags[1].access = NFC_GPD_ACCESS_READ_ONLY;
	tags[1].capacity = 144;
	tags[1].memory_cut = true;
	CHECK(nfc_gpd_tag_set_memory(&tags[1], memory, sizeof(memory)));
	CHECK(nfc_gpd_tag_set_ndef(&tags[1], hello, sizeof(hello)));
	snapshot->tags = tags;
	snapshot->tag_count = 2;
}

static void test_round_trip(void)
{
	struct nfc_gpd_snapshot snapshot, got;
	struct nfc_gpd_tag tags[2];
	const struct nfc_gpd_tag *tag;
	struct nfc_gpd_wire w;

	fill(&snapshot, tags);
	nfc_gpd_wire_init(&w);
	nfc_gpd_snapshot_encode(&w, &snapshot);
	CHECK(!w.failed);
	CHECK(nfc_gpd_snapshot_decode(&got, w.data, w.size));
	CHECK(got.time == 1700000000.5 && got.service[0] == '\0');
	CHECK(got.has_devices && got.device_count == 2);
	CHECK(strcmp(got.devices[0].name, "Reader A") == 0);
	CHECK(got.devices[0].state == NFC_GPD_DEVICE_TAG);
	CHECK(got.devices[0].tag == 2);
	CHECK(got.devices[1].state == NFC_GPD_DEVICE_UNAVAILABLE);
	CHECK(got.has_tags && got.tag_count == 2);
	tag = &got.tags[0];
	CHECK(tag->id == 1 && tag->arrived == 10 && tag->left == 12);
	CHECK(strcmp(tag->type, "MIFARE Classic 1K") == 0);
	CHECK(strcmp(tag->technology, "ISO 14443 Type A") == 0);
	CHECK(tag->family == NFC_GPD_TAG_CLASSIC);
	CHECK(tag->memory_size == 0 && !tag->has_ndef && !tag->ndef);
	tag = &got.tags[1];
	CHECK(tag->id == 2 && tag->left == 0);
	CHECK(strcmp(tag->reader, "Reader A") == 0);
	CHECK(tag->atr_size == 6 && tag->atr[0] == 0x3b);
	CHECK(tag->uid_size == 4 && tag->uid[3] == 0xc3);
	CHECK(tag->family == NFC_GPD_TAG_TYPE2);
	CHECK(tag->read == NFC_GPD_READ_DONE);
	CHECK(tag->access == NFC_GPD_ACCESS_READ_ONLY);
	CHECK(tag->capacity == 144 && tag->memory_cut);
	CHECK(tag->memory_size == 5 && tag->memory[4] == 5);
	CHECK(tag->has_ndef && tag->ndef_size == sizeof(hello));
	CHECK(memcmp(tag->ndef, hello, sizeof(hello)) == 0);
	CHECK(nfc_gpd_snapshot_tag(&got, 2) == tag);
	CHECK(nfc_gpd_snapshot_tag(&got, 3) == NULL);
	CHECK(nfc_gpd_snapshot_tag(&got, 0) == NULL);
	nfc_gpd_snapshot_free(&got);
	CHECK(!got.tags && got.tag_count == 0);
	nfc_gpd_wire_free(&w);
	nfc_gpd_tag_free(&tags[1]);
}

static void test_service_and_missing_sections(void)
{
	struct nfc_gpd_snapshot snapshot = {.time = 5}, got;
	struct nfc_gpd_wire w;
	size_t mark;

	snprintf(snapshot.service, sizeof(snapshot.service), "no service");
	nfc_gpd_wire_init(&w);
	/* A section of a later version is skipped. */
	mark = nfc_gpd_wire_begin(&w, 99);
	nfc_gpd_put_str(&w, "later");
	nfc_gpd_wire_end(&w, mark);
	nfc_gpd_snapshot_encode(&w, &snapshot);
	CHECK(nfc_gpd_snapshot_decode(&got, w.data, w.size));
	CHECK(got.time == 5 && strcmp(got.service, "no service") == 0);
	CHECK(!got.has_devices && !got.has_tags);
	CHECK(got.device_count == 0 && got.tag_count == 0);
	nfc_gpd_snapshot_free(&got);
	/* Nothing at all is a snapshot too. */
	CHECK(nfc_gpd_snapshot_decode(&got, NULL, 0));
	CHECK(!got.has_tags);
	nfc_gpd_snapshot_free(&got);
	nfc_gpd_wire_free(&w);
}

static void test_damage(void)
{
	struct nfc_gpd_snapshot snapshot, got;
	struct nfc_gpd_tag tags[2];
	struct nfc_gpd_wire w;
	size_t whole = 0;

	fill(&snapshot, tags);
	nfc_gpd_wire_init(&w);
	nfc_gpd_snapshot_encode(&w, &snapshot);
	/* Cut anywhere, a payload is refused or holds whole sections: it is
	 * never read past its end, and nothing leaks. */
	for (size_t size = 0; size < w.size; size++) {
		uint8_t *copy = malloc(size ? size : 1);

		CHECK(copy != NULL);
		if (!copy)
			continue;
		memcpy(copy, w.data, size);
		if (nfc_gpd_snapshot_decode(&got, copy, size)) {
			whole++;
			CHECK(!got.has_tags);
			nfc_gpd_snapshot_free(&got);
		}
		free(copy);
	}
	/* Before the first section, and after each of the three first. */
	CHECK(whole == 4);
	nfc_gpd_wire_free(&w);
	nfc_gpd_tag_free(&tags[1]);
}

/* Encodes one section holding a count and nothing else. */
static bool decode_count(uint32_t section, uint32_t count)
{
	struct nfc_gpd_snapshot got;
	struct nfc_gpd_wire w;
	size_t mark;
	bool ok;

	nfc_gpd_wire_init(&w);
	mark = nfc_gpd_wire_begin(&w, section);
	nfc_gpd_put_u32(&w, count);
	nfc_gpd_wire_end(&w, mark);
	ok = nfc_gpd_snapshot_decode(&got, w.data, w.size);
	if (ok)
		nfc_gpd_snapshot_free(&got);
	nfc_gpd_wire_free(&w);
	return ok;
}

static void test_limits(void)
{
	struct nfc_gpd_snapshot snapshot, got;
	struct nfc_gpd_tag tags[2];
	struct nfc_gpd_wire w;

	CHECK(decode_count(NFC_GPD_SECTION_DEVICES, 0));
	CHECK(decode_count(NFC_GPD_SECTION_TAGS, 0));
	/* More than a snapshot may hold, or than the payload has. */
	CHECK(!decode_count(NFC_GPD_SECTION_DEVICES, NFC_GPD_DEVICES_MAX + 1));
	CHECK(!decode_count(NFC_GPD_SECTION_DEVICES, 1));
	CHECK(!decode_count(NFC_GPD_SECTION_TAGS, NFC_GPD_TAGS_MAX + 1));
	CHECK(!decode_count(NFC_GPD_SECTION_TAGS, 1));
	CHECK(!decode_count(NFC_GPD_SECTION_TAGS, 0xffffffffU));

	/* A UID longer than any is refused, not cut. */
	fill(&snapshot, tags);
	tags[1].uid_size = NFC_GPD_UID_MAX;
	nfc_gpd_wire_init(&w);
	nfc_gpd_snapshot_encode(&w, &snapshot);
	CHECK(nfc_gpd_snapshot_decode(&got, w.data, w.size));
	nfc_gpd_snapshot_free(&got);
	for (size_t i = 0; i + 4 <= w.size; i++) {
		/* The length of the UID becomes one more than the most. */
		if (w.data[i] == 0 && w.data[i + 1] == 0 &&
		    w.data[i + 2] == 0 && w.data[i + 3] == NFC_GPD_UID_MAX &&
		    w.data[i + 4] == 0x04) {
			w.data[i + 3] = NFC_GPD_UID_MAX + 1;
			break;
		}
	}
	CHECK(!nfc_gpd_snapshot_decode(&got, w.data, w.size));
	nfc_gpd_wire_free(&w);
	nfc_gpd_tag_free(&tags[1]);
}

int main(void)
{
	test_round_trip();
	test_service_and_missing_sections();
	test_damage();
	test_limits();
	if (failures)
		return 1;
	puts("snapshot tests passed");
	return 0;
}
