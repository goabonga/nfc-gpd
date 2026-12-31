/* SPDX-License-Identifier: MIT */
/* Copyright (c) 2026 Chris <goabonga@pm.me> */

#include "fixture.h"
#include "tag.h"

/* The answer to reset a PC/SC reader makes for a storage card following
 * standard and named name. */
static void storage(struct nfc_gpd_tag *tag, uint8_t standard, unsigned name)
{
	static const uint8_t head[] = {0x3b, 0x8f, 0x80, 0x01, 0x80, 0x4f,
				       0x0c, 0xa0, 0x00, 0x00, 0x03, 0x06};

	memset(tag, 0, sizeof(*tag));
	memcpy(tag->atr, head, sizeof(head));
	tag->atr[12] = standard;
	tag->atr[13] = (uint8_t)(name >> 8U);
	tag->atr[14] = (uint8_t)(name & 0xffU);
	tag->atr_size = 20;
	nfc_gpd_tag_identify(tag);
}

static void test_storage_cards(void)
{
	struct nfc_gpd_tag tag;

	storage(&tag, 0x03, 0x0003);
	CHECK(tag.family == NFC_GPD_TAG_TYPE2);
	CHECK(strcmp(tag.type, "MIFARE Ultralight or NTAG") == 0);
	CHECK(strcmp(tag.technology, "ISO 14443 Type A") == 0);
	storage(&tag, 0x03, 0x003a);
	CHECK(tag.family == NFC_GPD_TAG_TYPE2);
	CHECK(strcmp(tag.type, "MIFARE Ultralight C") == 0);
	storage(&tag, 0x03, 0x0001);
	CHECK(tag.family == NFC_GPD_TAG_CLASSIC);
	CHECK(strcmp(tag.type, "MIFARE Classic 1K") == 0);
	storage(&tag, 0x03, 0x0002);
	CHECK(strcmp(tag.type, "MIFARE Classic 4K") == 0);
	storage(&tag, 0x03, 0x0026);
	CHECK(tag.family == NFC_GPD_TAG_CLASSIC);
	CHECK(strcmp(tag.type, "MIFARE Mini") == 0);
	storage(&tag, 0x11, 0x003b);
	CHECK(tag.family == NFC_GPD_TAG_OTHER);
	CHECK(strcmp(tag.type, "FeliCa") == 0);
	CHECK(strcmp(tag.technology, "FeliCa") == 0);
	storage(&tag, 0x0b, 0x0014);
	CHECK(tag.family == NFC_GPD_TAG_OTHER);
	CHECK(strcmp(tag.type, "ICODE SLI") == 0);
	CHECK(strcmp(tag.technology, "ISO 15693") == 0);
	/* A card the table does not know keeps its number... */
	storage(&tag, 0x07, 0x0abc);
	CHECK(tag.family == NFC_GPD_TAG_OTHER);
	CHECK(strcmp(tag.type, "Storage card 0ABC") == 0);
	CHECK(strcmp(tag.technology, "ISO 14443 Type B") == 0);
	/* ...and a Type A card without a name is tried as a Type 2 tag. */
	storage(&tag, 0x03, 0x0000);
	CHECK(tag.family == NFC_GPD_TAG_TYPE2);
	CHECK(strcmp(tag.type, "Storage card") == 0);
	storage(&tag, 0x07, 0x0000);
	CHECK(tag.family == NFC_GPD_TAG_OTHER);
	storage(&tag, 0x00, 0x0000);
	CHECK(strcmp(tag.technology, "Contactless") == 0);
}

static void identify(struct nfc_gpd_tag *tag, const uint8_t *atr, size_t size)
{
	memset(tag, 0, sizeof(*tag));
	memcpy(tag->atr, atr, size);
	tag->atr_size = size;
	nfc_gpd_tag_identify(tag);
}

static void test_other_cards(void)
{
	static const uint8_t desfire[] = {0x3b, 0x81, 0x80, 0x01, 0x80, 0x80};
	static const uint8_t contact[] = {0x3b, 0x95, 0x13, 0x81, 0x01, 0x80,
					  0x73, 0xff, 0x01, 0x00, 0x0b};
	/* As a storage card, but for the identifier of the workgroup. */
	static const uint8_t other[] = {
	    0x3b, 0x8f, 0x80, 0x01, 0x80, 0x4f, 0x0c, 0xa0, 0x00, 0x00,
	    0x03, 0x07, 0x03, 0x00, 0x03, 0x00, 0x00, 0x00, 0x00, 0x68};
	struct nfc_gpd_tag tag;

	identify(&tag, desfire, sizeof(desfire));
	CHECK(tag.family == NFC_GPD_TAG_TYPE4);
	CHECK(strcmp(tag.type, "ISO 14443-4 card") == 0);
	CHECK(strcmp(tag.technology, "ISO 14443-4") == 0);
	identify(&tag, other, sizeof(other));
	CHECK(tag.family == NFC_GPD_TAG_TYPE4);
	identify(&tag, contact, sizeof(contact));
	CHECK(tag.family == NFC_GPD_TAG_CONTACT);
	CHECK(strcmp(tag.type, "Card with contacts") == 0);
	/* An answer cut short, or longer than it says, is no contactless
	 * one; nor is no answer at all. */
	identify(&tag, desfire, sizeof(desfire) - 1);
	CHECK(tag.family == NFC_GPD_TAG_CONTACT);
	identify(&tag, other, sizeof(other) - 3);
	CHECK(tag.family == NFC_GPD_TAG_CONTACT);
	identify(&tag, desfire, 0);
	CHECK(tag.family == NFC_GPD_TAG_CONTACT);
}

static void test_copy(void)
{
	static const uint8_t memory[] = {1, 2, 3, 4};
	struct nfc_gpd_tag tag = {.id = 7, .arrived = 12.5}, copy;

	snprintf(tag.reader, sizeof(tag.reader), "reader");
	CHECK(nfc_gpd_tag_set_memory(&tag, memory, sizeof(memory)));
	CHECK(nfc_gpd_tag_set_memory(&tag, memory, 3));
	CHECK(tag.memory_size == 3 && !tag.has_ndef);
	/* An empty message is a message. */
	CHECK(nfc_gpd_tag_set_ndef(&tag, NULL, 0));
	CHECK(tag.has_ndef && tag.ndef_size == 0);
	CHECK(nfc_gpd_tag_copy(&copy, &tag));
	CHECK(copy.id == 7 && copy.arrived == 12.5);
	CHECK(strcmp(copy.reader, "reader") == 0);
	CHECK(copy.memory != tag.memory && copy.memory_size == 3);
	CHECK(memcmp(copy.memory, memory, 3) == 0);
	CHECK(copy.has_ndef && copy.ndef_size == 0);
	CHECK(nfc_gpd_tag_set_ndef(&tag, memory + 1, 2));
	nfc_gpd_tag_free(&copy);
	CHECK(nfc_gpd_tag_copy(&copy, &tag));
	CHECK(copy.ndef_size == 2 && copy.ndef[0] == 2);
	nfc_gpd_tag_free(&copy);
	nfc_gpd_tag_free(&tag);
	CHECK(!tag.memory && !tag.ndef && tag.id == 0);
}

static void test_hex(void)
{
	static const uint8_t bytes[] = {0x04, 0xa1, 0xff};
	char text[16];

	CHECK(strcmp(nfc_gpd_hex(text, sizeof(text), bytes, 3, ":"),
		     "04:A1:FF") == 0);
	CHECK(strcmp(nfc_gpd_hex(text, sizeof(text), bytes, 3, ""), "04A1FF") ==
	      0);
	CHECK(strcmp(nfc_gpd_hex(text, sizeof(text), bytes, 0, ":"), "") == 0);
	/* What does not fit is left out, never half written. */
	CHECK(strcmp(nfc_gpd_hex(text, 8, bytes, 3, ":"), "04:A1") == 0);
	CHECK(strcmp(nfc_gpd_hex(text, 1, bytes, 3, ":"), "") == 0);
}

static void test_read_names(void)
{
	CHECK(strcmp(nfc_gpd_tag_read_name(NFC_GPD_READ_DONE), "read") == 0);
	CHECK(strstr(nfc_gpd_tag_read_name(NFC_GPD_READ_PARTIAL), "in part"));
	CHECK(strstr(nfc_gpd_tag_read_name(NFC_GPD_READ_FAILED), "answer"));
	CHECK(strstr(nfc_gpd_tag_read_name(NFC_GPD_READ_NONE), "kind"));
	CHECK(strstr(nfc_gpd_tag_read_name(99), "kind"));
}

int main(void)
{
	test_storage_cards();
	test_other_cards();
	test_copy();
	test_hex();
	test_read_names();
	if (failures)
		return 1;
	puts("tag tests passed");
	return 0;
}
