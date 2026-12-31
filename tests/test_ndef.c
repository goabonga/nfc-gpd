/* SPDX-License-Identifier: MIT */
/* Copyright (c) 2026 Chris <goabonga@pm.me> */

#include "fixture.h"
#include "ndef.h"

static struct nfc_gpd_ndef ndef;

static void test_text_and_uri(void)
{
	/* "Hello" in English, then https://example.org. */
	static const uint8_t message[] = {
	    0x91, 0x01, 0x08, 'T',  0x02, 'e', 'n',  'H', 'e', 'l',
	    'l',  'o',	0x51, 0x01, 0x0c, 'U', 0x04, 'e', 'x', 'a',
	    'm',  'p',	'l',  'e',  '.',  'o', 'r',  'g'};
	char name[160];

	CHECK(nfc_gpd_ndef_parse(message, sizeof(message), &ndef));
	CHECK(ndef.count == 2 && !ndef.more && !ndef.error);
	CHECK(ndef.records[0].kind == NFC_GPD_NDEF_TEXT);
	CHECK(strcmp(ndef.records[0].language, "en") == 0);
	CHECK(strcmp(ndef.records[0].text, "Hello") == 0);
	CHECK(!ndef.records[0].cut);
	CHECK(ndef.records[0].payload == message + 4);
	CHECK(ndef.records[0].payload_size == 8);
	nfc_gpd_ndef_describe(&ndef.records[0], name, sizeof(name));
	CHECK(strcmp(name, "Text") == 0);
	CHECK(ndef.records[1].kind == NFC_GPD_NDEF_URI);
	CHECK(strcmp(ndef.records[1].text, "https://example.org") == 0);
	nfc_gpd_ndef_describe(&ndef.records[1], name, sizeof(name));
	CHECK(strcmp(name, "URI") == 0);
}

static void test_uri_prefixes(void)
{
	uint8_t message[] = {0xd1, 0x01, 0x04, 'U', 0x00, 'a', ':', 'b'};

	CHECK(nfc_gpd_ndef_parse(message, sizeof(message), &ndef));
	CHECK(strcmp(ndef.records[0].text, "a:b") == 0);
	message[4] = 0x05;
	CHECK(nfc_gpd_ndef_parse(message, sizeof(message), &ndef));
	CHECK(strcmp(ndef.records[0].text, "tel:a:b") == 0);
	message[4] = 0x23;
	CHECK(nfc_gpd_ndef_parse(message, sizeof(message), &ndef));
	CHECK(strcmp(ndef.records[0].text, "urn:nfc:a:b") == 0);
	/* A code that stands for nothing adds nothing. */
	message[4] = 0x24;
	CHECK(nfc_gpd_ndef_parse(message, sizeof(message), &ndef));
	CHECK(strcmp(ndef.records[0].text, "a:b") == 0);
	message[4] = 0xff;
	CHECK(nfc_gpd_ndef_parse(message, sizeof(message), &ndef));
	CHECK(strcmp(ndef.records[0].text, "a:b") == 0);
}

static void test_utf16(void)
{
	/* "hé" and U+1F600, big-endian without a mark, then little-endian
	 * with one. */
	static const uint8_t big[] = {0xd1, 0x01, 0x0b, 'T',  0x82,
				      'f',  'r',  0x00, 'h',  0x00,
				      0xe9, 0xd8, 0x3d, 0xde, 0x00};
	static const uint8_t little[] = {0xd1, 0x01, 0x09, 'T',	 0x82, 'f', 'r',
					 0xff, 0xfe, 'h',  0x00, 0xe9, 0x00};

	CHECK(nfc_gpd_ndef_parse(big, sizeof(big), &ndef));
	CHECK(ndef.records[0].kind == NFC_GPD_NDEF_TEXT);
	CHECK(strcmp(ndef.records[0].language, "fr") == 0);
	CHECK(strcmp(ndef.records[0].text, "h\xc3\xa9\xf0\x9f\x98\x80") == 0);
	CHECK(nfc_gpd_ndef_parse(little, sizeof(little), &ndef));
	CHECK(strcmp(ndef.records[0].text, "h\xc3\xa9") == 0);
	/* A last byte alone is half a character. */
	{
		static const uint8_t odd[] = {0xd1, 0x01, 0x08, 'T',
					      0x82, 'f',  'r',	0xff,
					      0xfe, 'h',  0x00, 0xe9};

		CHECK(nfc_gpd_ndef_parse(odd, sizeof(odd), &ndef));
		CHECK(strcmp(ndef.records[0].text, "h?") == 0);
	}
}

static void test_unprintable(void)
{
	/* An escape sequence, a line break, a lone continuation byte, an
	 * overlong slash and a character cut by the end. */
	static const uint8_t message[] = {0xd1, 0x01, 0x0e, 'T', 0x02, 'e',
					  'n',	0x1b, '[',  'm', '\n', 0x80,
					  'a',	0xc0, 0xaf, 'b', 0xe2, 0x82};

	CHECK(nfc_gpd_ndef_parse(message, sizeof(message), &ndef));
	CHECK(strcmp(ndef.records[0].text, "?[m ?a??b??") == 0);
	{
		/* Nor does a language code or a type reach the terminal. */
		static const uint8_t odd[] = {0xd1, 0x01, 0x03, 'T',
					      0x02, 0x1b, 0x07};
		static const uint8_t type[] = {0xd2, 0x02, 0x00, 0x1b, ' '};
		char name[160];

		CHECK(nfc_gpd_ndef_parse(odd, sizeof(odd), &ndef));
		CHECK(strcmp(ndef.records[0].language, "??") == 0);
		CHECK(nfc_gpd_ndef_parse(type, sizeof(type), &ndef));
		nfc_gpd_ndef_describe(&ndef.records[0], name, sizeof(name));
		CHECK(strcmp(name, "MIME ??") == 0);
	}
}

static void test_other_records(void)
{
	/* A MIME record with an id, in the long form, then an empty one. */
	static const uint8_t message[] = {
	    0x8a, 0x0a, 0x00, 0x00, 0x00, 0x03, 0x02, 't', 'e',
	    'x',  't',	'/',  'p',  'l',  'a',	'i',  'n', 'i',
	    'd',  0xde, 0xad, 0xbe, 0x50, 0x00, 0x00};
	char name[160];

	CHECK(nfc_gpd_ndef_parse(message, sizeof(message), &ndef));
	CHECK(ndef.count == 2);
	CHECK(ndef.records[0].kind == NFC_GPD_NDEF_OTHER);
	CHECK(ndef.records[0].tnf == NFC_GPD_TNF_MIME);
	CHECK(strcmp(ndef.records[0].type, "text/plain") == 0);
	CHECK(ndef.records[0].payload_size == 3);
	CHECK(ndef.records[0].payload[0] == 0xde);
	CHECK(ndef.records[0].text[0] == '\0');
	nfc_gpd_ndef_describe(&ndef.records[0], name, sizeof(name));
	CHECK(strcmp(name, "MIME text/plain") == 0);
	CHECK(ndef.records[1].tnf == NFC_GPD_TNF_EMPTY);
	CHECK(ndef.records[1].payload_size == 0);
	nfc_gpd_ndef_describe(&ndef.records[1], name, sizeof(name));
	CHECK(strcmp(name, "Empty") == 0);
	{
		/* A text record too short to be one, a smart poster and an
		 * external type are known by their type. */
		static const uint8_t odd[] = {0x91, 0x01, 0x01, 'T', 0x05, 0x11,
					      0x02, 0x00, 'S',	'p', 0x54, 0x03,
					      0x00, 'a',  ':',	'b'};

		CHECK(nfc_gpd_ndef_parse(odd, sizeof(odd), &ndef));
		CHECK(ndef.count == 3);
		CHECK(ndef.records[0].kind == NFC_GPD_NDEF_OTHER);
		nfc_gpd_ndef_describe(&ndef.records[0], name, sizeof(name));
		CHECK(strcmp(name, "Well-known T") == 0);
		nfc_gpd_ndef_describe(&ndef.records[1], name, sizeof(name));
		CHECK(strcmp(name, "Well-known Sp") == 0);
		nfc_gpd_ndef_describe(&ndef.records[2], name, sizeof(name));
		CHECK(strcmp(name, "External a:b") == 0);
	}
}

static void test_damage(void)
{
	static const uint8_t text[] = {0xd1, 0x01, 0x08, 'T', 0x02, 'e',
				       'n',  'H',  'e',	 'l', 'l',  'o'};
	static const uint8_t no_end[] = {0x91, 0x01, 0x03, 'T', 0x02, 'e', 'n'};
	static const uint8_t chunked[] = {0xb1, 0x01, 0x01, 'T', 0x00};
	static const uint8_t huge[] = {0xc1, 0x01, 0xff, 0xff,
				       0xff, 0xff, 'T',	 0x00};
	static const uint8_t no_id[] = {0xd9, 0x01, 0x00};
	static const uint8_t long_id[] = {0xd9, 0x00, 0x00, 0x09, 'x'};

	CHECK(!nfc_gpd_ndef_parse(text, 0, &ndef));
	CHECK(ndef.count == 0 && ndef.error);
	/* Every cut of a message is seen, and reads nothing past it. */
	for (size_t size = 1; size < sizeof(text); size++) {
		uint8_t *copy = malloc(size);

		CHECK(copy != NULL);
		if (!copy)
			continue;
		memcpy(copy, text, size);
		CHECK(!nfc_gpd_ndef_parse(copy, size, &ndef));
		CHECK(ndef.count == 0 && ndef.error);
		free(copy);
	}
	/* The record before the damage is kept. */
	CHECK(!nfc_gpd_ndef_parse(no_end, sizeof(no_end), &ndef));
	CHECK(ndef.count == 1);
	CHECK(strcmp(ndef.error, "the message has no end") == 0);
	CHECK(!nfc_gpd_ndef_parse(chunked, sizeof(chunked), &ndef));
	CHECK(strcmp(ndef.error, "chunked records are not read") == 0);
	CHECK(!nfc_gpd_ndef_parse(huge, sizeof(huge), &ndef));
	CHECK(strcmp(ndef.error, "a record is longer than the message") == 0);
	CHECK(!nfc_gpd_ndef_parse(no_id, sizeof(no_id), &ndef));
	CHECK(!nfc_gpd_ndef_parse(long_id, sizeof(long_id), &ndef));
}

static void test_limits(void)
{
	uint8_t many[3 * (NFC_GPD_NDEF_RECORDS_MAX + 2)];
	uint8_t big[6 + 1 + 2 * NFC_GPD_NDEF_TEXT_MAX];
	size_t records = sizeof(many) / 3;

	/* More empty records than are kept. */
	for (size_t i = 0; i < records; i++) {
		many[3 * i] = 0x10;
		many[3 * i + 1] = 0;
		many[3 * i + 2] = 0;
	}
	many[3 * (records - 1)] = 0x50;
	CHECK(nfc_gpd_ndef_parse(many, sizeof(many), &ndef));
	CHECK(ndef.count == NFC_GPD_NDEF_RECORDS_MAX && ndef.more);
	many[3 * (records - 1)] = 0x10;
	CHECK(!nfc_gpd_ndef_parse(many, sizeof(many), &ndef));

	/* A URI longer than what is kept is cut, and says so. */
	memset(big, 'a', sizeof(big));
	big[0] = 0xc1;
	big[1] = 0x01;
	big[2] = 0;
	big[3] = 0;
	big[4] = (uint8_t)((sizeof(big) - 7) >> 8U);
	big[5] = (uint8_t)((sizeof(big) - 7) & 0xffU);
	big[6] = 'U';
	big[7] = 0x00;
	CHECK(nfc_gpd_ndef_parse(big, sizeof(big), &ndef));
	CHECK(ndef.records[0].kind == NFC_GPD_NDEF_URI);
	CHECK(ndef.records[0].cut);
	CHECK(strlen(ndef.records[0].text) == NFC_GPD_NDEF_TEXT_MAX - 1);
}

int main(void)
{
	test_text_and_uri();
	test_uri_prefixes();
	test_utf16();
	test_unprintable();
	test_other_records();
	test_damage();
	test_limits();
	if (failures)
		return 1;
	puts("ndef tests passed");
	return 0;
}
