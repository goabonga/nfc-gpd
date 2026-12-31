/* SPDX-License-Identifier: MIT */
/* Copyright (c) 2026 Chris <goabonga@pm.me> */

#include "fixture.h"
#include "tagread.h"

#include <errno.h>

/* A tag standing behind a reader, as the commands of the daemon see it. */
struct fake {
	uint8_t uid[10];
	size_t uid_size;
	/* A Type 2 tag: its pages. */
	uint8_t pages[1024];
	size_t pages_size;
	/* A Type 4 tag: its capability container and its NDEF file. */
	bool application;
	uint8_t cc[15];
	uint8_t file[600];
	size_t file_size;
	unsigned selected;
	/* The commands left before the tag goes away; -1 for a tag that
	 * stays. */
	int budget;
	int commands;
	bool wrote;
};

static int reply(uint8_t *answer, size_t *size, const uint8_t *data,
		 size_t count, unsigned status)
{
	if (count)
		memcpy(answer, data, count);
	answer[count] = (uint8_t)(status >> 8U);
	answer[count + 1] = (uint8_t)(status & 0xffU);
	*size = count + 2;
	return 0;
}

static int transmit(void *context, const uint8_t *command, size_t length,
		    uint8_t *answer, size_t *size)
{
	static const uint8_t application[] = {0xd2, 0x76, 0x00, 0x00,
					      0x85, 0x01, 0x01};
	struct fake *fake = context;

	fake->commands++;
	if (fake->budget == 0)
		return ENODEV;
	if (fake->budget > 0)
		fake->budget--;
	if (length < 5)
		return reply(answer, size, NULL, 0, 0x6700);
	/* Only reads and selections are ever sent. */
	if (command[1] != 0xca && command[1] != 0xb0 && command[1] != 0xa4)
		fake->wrote = true;
	if (command[0] == 0xff && command[1] == 0xca)
		return reply(answer, size, fake->uid, fake->uid_size, 0x9000);
	if (command[0] == 0xff && command[1] == 0xb0) {
		size_t at = ((size_t)command[2] << 8U | command[3]) * 4;

		if (at + command[4] > fake->pages_size)
			return reply(answer, size, NULL, 0, 0x6300);
		return reply(answer, size, fake->pages + at, command[4],
			     0x9000);
	}
	if (command[0] == 0x00 && command[1] == 0xa4 && command[2] == 0x04) {
		if (!fake->application || length != 13 ||
		    memcmp(command + 5, application, 7) != 0)
			return reply(answer, size, NULL, 0, 0x6a82);
		return reply(answer, size, NULL, 0, 0x9000);
	}
	if (command[0] == 0x00 && command[1] == 0xa4) {
		fake->selected = (unsigned)command[5] << 8U | command[6];
		if (fake->selected != 0xe103 && fake->selected != 0xe104)
			return reply(answer, size, NULL, 0, 0x6a82);
		return reply(answer, size, NULL, 0, 0x9000);
	}
	if (command[0] == 0x00 && command[1] == 0xb0) {
		size_t at = (size_t)command[2] << 8U | command[3];
		const uint8_t *from =
		    fake->selected == 0xe103 ? fake->cc : fake->file;
		size_t most = fake->selected == 0xe103 ? sizeof(fake->cc)
						       : fake->file_size;

		if (at + command[4] > most)
			return reply(answer, size, NULL, 0, 0x6b00);
		return reply(answer, size, from + at, command[4], 0x9000);
	}
	return reply(answer, size, NULL, 0, 0x6d00);
}

static const uint8_t hello[] = {0xd1, 0x01, 0x08, 'T', 0x02, 'e',
				'n',  'H',  'e',  'l', 'l',  'o'};

/* An NTAG213-like tag: 144 bytes of data holding message. */
static void type2(struct fake *fake, const uint8_t *message, size_t size)
{
	static const uint8_t head[] = {0x04, 0xa1, 0xb2, 0x9f, 0xc3, 0xd4,
				       0xe5, 0xf6, 0x44, 0x48, 0x00, 0x00,
				       0xe1, 0x10, 0x12, 0x00};
	static const uint8_t uid[] = {0x04, 0xa1, 0xb2, 0xc3, 0xd4, 0xe5, 0xf6};
	/* A lock control block comes first on these tags. */
	static const uint8_t lock[] = {0x01, 0x03, 0xa0, 0x0c, 0x34};
	size_t at = sizeof(head);

	memset(fake, 0, sizeof(*fake));
	fake->budget = -1;
	memcpy(fake->uid, uid, sizeof(uid));
	fake->uid_size = sizeof(uid);
	memcpy(fake->pages, head, sizeof(head));
	memcpy(fake->pages + at, lock, sizeof(lock));
	at += sizeof(lock);
	fake->pages[at++] = 0x03;
	fake->pages[at++] = (uint8_t)size;
	memcpy(fake->pages + at, message, size);
	fake->pages[at + size] = 0xfe;
	fake->pages_size = 180; /* 45 pages */
}

static void start(struct nfc_gpd_tag *tag, uint32_t family)
{
	memset(tag, 0, sizeof(*tag));
	tag->family = family;
}

static void test_type2(void)
{
	struct fake fake;
	struct nfc_gpd_tag tag;

	type2(&fake, hello, sizeof(hello));
	start(&tag, NFC_GPD_TAG_TYPE2);
	nfc_gpd_tag_read(&tag, transmit, &fake);
	CHECK(tag.uid_size == 7 && memcmp(tag.uid, fake.uid, 7) == 0);
	CHECK(tag.read == NFC_GPD_READ_DONE);
	CHECK(tag.capacity == 144);
	CHECK(tag.access == NFC_GPD_ACCESS_WRITABLE);
	/* The four first pages and the data area. */
	CHECK(tag.memory_size == 160 && !tag.memory_cut);
	CHECK(memcmp(tag.memory, fake.pages, 160) == 0);
	CHECK(tag.has_ndef && tag.ndef_size == sizeof(hello));
	CHECK(memcmp(tag.ndef, hello, sizeof(hello)) == 0);
	CHECK(!fake.wrote);
	nfc_gpd_tag_free(&tag);

	/* Read-only, and with a message that is there but empty. */
	type2(&fake, hello, 0);
	fake.pages[15] = 0x0f;
	start(&tag, NFC_GPD_TAG_TYPE2);
	nfc_gpd_tag_read(&tag, transmit, &fake);
	CHECK(tag.access == NFC_GPD_ACCESS_READ_ONLY);
	CHECK(tag.has_ndef && tag.ndef_size == 0);
	nfc_gpd_tag_free(&tag);
}

static void test_type2_without_ndef(void)
{
	struct fake fake;
	struct nfc_gpd_tag tag;

	/* A blank MIFARE Ultralight: sixteen pages and nothing announced. */
	type2(&fake, hello, sizeof(hello));
	memset(fake.pages + 12, 0, 4);
	fake.pages_size = 64;
	start(&tag, NFC_GPD_TAG_TYPE2);
	nfc_gpd_tag_read(&tag, transmit, &fake);
	CHECK(tag.read == NFC_GPD_READ_DONE);
	CHECK(tag.memory_size == 64 && tag.capacity == 0);
	CHECK(tag.access == NFC_GPD_ACCESS_UNKNOWN);
	CHECK(!tag.has_ndef && !tag.ndef);
	nfc_gpd_tag_free(&tag);

	/* A tag that announces storage but holds no message. */
	type2(&fake, hello, sizeof(hello));
	fake.pages[16 + 5] = 0xfe;
	start(&tag, NFC_GPD_TAG_TYPE2);
	nfc_gpd_tag_read(&tag, transmit, &fake);
	CHECK(tag.read == NFC_GPD_READ_DONE && tag.capacity == 144);
	CHECK(!tag.has_ndef);
	nfc_gpd_tag_free(&tag);
}

static void test_type2_cut_short(void)
{
	struct fake fake;
	struct nfc_gpd_tag tag;

	/* The tag leaves after the UID and three reads. */
	type2(&fake, hello, sizeof(hello));
	fake.budget = 4;
	start(&tag, NFC_GPD_TAG_TYPE2);
	nfc_gpd_tag_read(&tag, transmit, &fake);
	CHECK(tag.read == NFC_GPD_READ_PARTIAL);
	CHECK(tag.memory_size == 48);
	/* The message was in what came. */
	CHECK(tag.has_ndef && tag.ndef_size == sizeof(hello));
	nfc_gpd_tag_free(&tag);

	/* It leaves in the middle of the message. */
	type2(&fake, hello, sizeof(hello));
	fake.budget = 2;
	start(&tag, NFC_GPD_TAG_TYPE2);
	nfc_gpd_tag_read(&tag, transmit, &fake);
	CHECK(tag.read == NFC_GPD_READ_PARTIAL && tag.memory_size == 16);
	CHECK(!tag.has_ndef);
	nfc_gpd_tag_free(&tag);

	/* It leaves before its first page, then before its UID. */
	type2(&fake, hello, sizeof(hello));
	fake.budget = 1;
	start(&tag, NFC_GPD_TAG_TYPE2);
	nfc_gpd_tag_read(&tag, transmit, &fake);
	CHECK(tag.read == NFC_GPD_READ_FAILED && tag.uid_size == 7);
	CHECK(!tag.memory && tag.memory_size == 0);
	nfc_gpd_tag_free(&tag);
	fake.budget = 0;
	start(&tag, NFC_GPD_TAG_TYPE2);
	nfc_gpd_tag_read(&tag, transmit, &fake);
	CHECK(tag.read == NFC_GPD_READ_FAILED && tag.uid_size == 0);
	nfc_gpd_tag_free(&tag);

	/* A tag smaller than it announces. */
	type2(&fake, hello, sizeof(hello));
	fake.pages_size = 64;
	start(&tag, NFC_GPD_TAG_TYPE2);
	nfc_gpd_tag_read(&tag, transmit, &fake);
	CHECK(tag.read == NFC_GPD_READ_PARTIAL && tag.memory_size == 64);
	nfc_gpd_tag_free(&tag);
}

static void test_type2_blocks(void)
{
	static const uint8_t plain[] = {0x00, 0x00, 0x03, 0x02, 0xaa, 0xbb};
	static const uint8_t ended[] = {0xfe, 0x03, 0x01, 0xaa};
	static const uint8_t overrun[] = {0x03, 0x09, 0xaa};
	static const uint8_t skipped[] = {0x02, 0x03, 1, 2,    3,
					  0xfd, 0x01, 9, 0x03, 0x00};
	static const uint8_t no_length[] = {0x03};
	static const uint8_t half_length[] = {0x03, 0xff, 0x01};
	uint8_t big[4 + 300] = {0x03, 0xff, 0x01, 0x2c};
	const uint8_t *message = NULL;
	size_t size = 99;

	CHECK(nfc_gpd_type2_ndef(plain, sizeof(plain), &message, &size));
	CHECK(message == plain + 4 && size == 2);
	CHECK(!nfc_gpd_type2_ndef(ended, sizeof(ended), &message, &size));
	CHECK(!nfc_gpd_type2_ndef(overrun, sizeof(overrun), &message, &size));
	CHECK(nfc_gpd_type2_ndef(skipped, sizeof(skipped), &message, &size));
	CHECK(size == 0);
	CHECK(!nfc_gpd_type2_ndef(no_length, 1, &message, &size));
	CHECK(!nfc_gpd_type2_ndef(half_length, 3, &message, &size));
	CHECK(!nfc_gpd_type2_ndef(plain, 0, &message, &size));
	/* A long message has its length on three bytes. */
	CHECK(nfc_gpd_type2_ndef(big, sizeof(big), &message, &size));
	CHECK(message == big + 4 && size == 300);
	CHECK(!nfc_gpd_type2_ndef(big, sizeof(big) - 1, &message, &size));
}

/* A Type 4 tag holding message in the file E104. */
static void type4(struct fake *fake, const uint8_t *message, size_t size)
{
	static const uint8_t cc[] = {0x00, 0x0f, 0x20, 0x00, 0x3b,
				     0x00, 0x34, 0x04, 0x06, 0xe1,
				     0x04, 0x02, 0x00, 0x00, 0x00};
	static const uint8_t uid[] = {0x08, 0x11, 0x22, 0x33};

	memset(fake, 0, sizeof(*fake));
	fake->budget = -1;
	fake->application = true;
	memcpy(fake->uid, uid, sizeof(uid));
	fake->uid_size = sizeof(uid);
	memcpy(fake->cc, cc, sizeof(cc));
	fake->file[0] = (uint8_t)(size >> 8U);
	fake->file[1] = (uint8_t)(size & 0xffU);
	memcpy(fake->file + 2, message, size);
	fake->file_size = 2 + size;
}

static void test_type4(void)
{
	uint8_t big[400];
	struct fake fake;
	struct nfc_gpd_tag tag;

	type4(&fake, hello, sizeof(hello));
	start(&tag, NFC_GPD_TAG_TYPE4);
	nfc_gpd_tag_read(&tag, transmit, &fake);
	CHECK(tag.uid_size == 4 && tag.read == NFC_GPD_READ_DONE);
	CHECK(tag.capacity == 510);
	CHECK(tag.access == NFC_GPD_ACCESS_WRITABLE);
	CHECK(tag.has_ndef && tag.ndef_size == sizeof(hello));
	CHECK(memcmp(tag.ndef, hello, sizeof(hello)) == 0);
	/* The container, then the file. */
	CHECK(tag.memory_size == 15 + 2 + sizeof(hello));
	CHECK(memcmp(tag.memory, fake.cc, 15) == 0);
	CHECK(memcmp(tag.memory + 15, fake.file, 2 + sizeof(hello)) == 0);
	CHECK(!fake.wrote);
	nfc_gpd_tag_free(&tag);

	/* A message longer than one read, on a read-only tag. */
	for (size_t i = 0; i < sizeof(big); i++)
		big[i] = (uint8_t)i;
	type4(&fake, big, sizeof(big));
	fake.cc[14] = 0xff;
	start(&tag, NFC_GPD_TAG_TYPE4);
	nfc_gpd_tag_read(&tag, transmit, &fake);
	CHECK(tag.read == NFC_GPD_READ_DONE);
	CHECK(tag.access == NFC_GPD_ACCESS_READ_ONLY);
	CHECK(tag.ndef_size == sizeof(big));
	CHECK(tag.ndef && memcmp(tag.ndef, big, sizeof(big)) == 0);
	nfc_gpd_tag_free(&tag);

	/* An empty message. */
	type4(&fake, hello, 0);
	start(&tag, NFC_GPD_TAG_TYPE4);
	nfc_gpd_tag_read(&tag, transmit, &fake);
	CHECK(tag.read == NFC_GPD_READ_DONE);
	CHECK(tag.has_ndef && tag.ndef_size == 0);
	nfc_gpd_tag_free(&tag);
}

static void test_type4_refusals(void)
{
	struct fake fake;
	struct nfc_gpd_tag tag;
	int commands;

	/* A card that is no NFC tag is asked once, and left alone. */
	type4(&fake, hello, sizeof(hello));
	fake.application = false;
	start(&tag, NFC_GPD_TAG_TYPE4);
	nfc_gpd_tag_read(&tag, transmit, &fake);
	CHECK(tag.read == NFC_GPD_READ_DONE && tag.uid_size == 4);
	CHECK(!tag.has_ndef && !tag.memory && fake.commands == 2);
	nfc_gpd_tag_free(&tag);

	/* A message that is not for everyone is not read. */
	type4(&fake, hello, sizeof(hello));
	fake.cc[13] = 0x80;
	start(&tag, NFC_GPD_TAG_TYPE4);
	nfc_gpd_tag_read(&tag, transmit, &fake);
	CHECK(tag.read == NFC_GPD_READ_DONE && !tag.has_ndef);
	CHECK(tag.memory_size == 15 && fake.selected == 0xe103);
	nfc_gpd_tag_free(&tag);

	/* A container that describes no NDEF file. */
	type4(&fake, hello, sizeof(hello));
	fake.cc[7] = 0x05;
	start(&tag, NFC_GPD_TAG_TYPE4);
	nfc_gpd_tag_read(&tag, transmit, &fake);
	CHECK(tag.read == NFC_GPD_READ_PARTIAL && !tag.has_ndef);
	nfc_gpd_tag_free(&tag);

	/* A tag that allows no byte per read, or names a file it has not. */
	type4(&fake, hello, sizeof(hello));
	fake.cc[3] = fake.cc[4] = 0;
	start(&tag, NFC_GPD_TAG_TYPE4);
	nfc_gpd_tag_read(&tag, transmit, &fake);
	CHECK(tag.read == NFC_GPD_READ_PARTIAL && !tag.has_ndef);
	nfc_gpd_tag_free(&tag);
	type4(&fake, hello, sizeof(hello));
	fake.cc[10] = 0x05;
	start(&tag, NFC_GPD_TAG_TYPE4);
	nfc_gpd_tag_read(&tag, transmit, &fake);
	CHECK(tag.read == NFC_GPD_READ_PARTIAL && !tag.has_ndef);
	nfc_gpd_tag_free(&tag);

	/* A file shorter than the length it starts with. */
	type4(&fake, hello, sizeof(hello));
	fake.file[1] = 200;
	start(&tag, NFC_GPD_TAG_TYPE4);
	nfc_gpd_tag_read(&tag, transmit, &fake);
	CHECK(tag.read == NFC_GPD_READ_PARTIAL && !tag.has_ndef);
	CHECK(tag.memory_size == 17);
	nfc_gpd_tag_free(&tag);

	/* Wherever the tag leaves, the reading ends without a message. */
	type4(&fake, hello, sizeof(hello));
	start(&tag, NFC_GPD_TAG_TYPE4);
	nfc_gpd_tag_read(&tag, transmit, &fake);
	commands = fake.commands;
	nfc_gpd_tag_free(&tag);
	for (int budget = 0; budget < commands; budget++) {
		type4(&fake, hello, sizeof(hello));
		fake.budget = budget;
		start(&tag, NFC_GPD_TAG_TYPE4);
		nfc_gpd_tag_read(&tag, transmit, &fake);
		CHECK(!tag.has_ndef);
		CHECK(tag.read != NFC_GPD_READ_NONE);
		CHECK(budget < 2 || tag.read == NFC_GPD_READ_PARTIAL);
		nfc_gpd_tag_free(&tag);
	}
}

static void test_other_families(void)
{
	struct fake fake;
	struct nfc_gpd_tag tag;

	/* A MIFARE Classic gives its UID; its sectors are not tried. */
	type2(&fake, hello, sizeof(hello));
	start(&tag, NFC_GPD_TAG_CLASSIC);
	nfc_gpd_tag_read(&tag, transmit, &fake);
	CHECK(tag.read == NFC_GPD_READ_NONE && tag.uid_size == 7);
	CHECK(fake.commands == 1 && !tag.memory);
	nfc_gpd_tag_free(&tag);
	start(&tag, NFC_GPD_TAG_OTHER);
	nfc_gpd_tag_read(&tag, transmit, &fake);
	CHECK(tag.read == NFC_GPD_READ_NONE && tag.uid_size == 7);
	nfc_gpd_tag_free(&tag);

	/* A card with contacts is sent nothing at all. */
	type2(&fake, hello, sizeof(hello));
	start(&tag, NFC_GPD_TAG_CONTACT);
	nfc_gpd_tag_read(&tag, transmit, &fake);
	CHECK(tag.read == NFC_GPD_READ_NONE && tag.uid_size == 0);
	CHECK(fake.commands == 0);
	nfc_gpd_tag_free(&tag);

	/* A reader that has no UID to give. */
	type2(&fake, hello, sizeof(hello));
	fake.uid_size = 0;
	start(&tag, NFC_GPD_TAG_OTHER);
	nfc_gpd_tag_read(&tag, transmit, &fake);
	CHECK(tag.read == NFC_GPD_READ_NONE && tag.uid_size == 0);
	nfc_gpd_tag_free(&tag);
}

int main(void)
{
	test_type2();
	test_type2_without_ndef();
	test_type2_cut_short();
	test_type2_blocks();
	test_type4();
	test_type4_refusals();
	test_other_families();
	if (failures)
		return 1;
	puts("tagread tests passed");
	return 0;
}
