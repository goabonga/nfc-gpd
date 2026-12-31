/* SPDX-License-Identifier: MIT */
/* Copyright (c) 2026 Chris <goabonga@pm.me> */

#include "tag.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

void nfc_gpd_tag_free(struct nfc_gpd_tag *tag)
{
	free(tag->memory);
	free(tag->ndef);
	memset(tag, 0, sizeof(*tag));
}

/* A copy of size bytes, never NULL for want of bytes to copy. */
static uint8_t *duplicate(const uint8_t *data, size_t size)
{
	uint8_t *copy = malloc(size ? size : 1);

	if (copy && size)
		memcpy(copy, data, size);
	return copy;
}

bool nfc_gpd_tag_set_memory(struct nfc_gpd_tag *tag, const uint8_t *data,
			    size_t size)
{
	uint8_t *copy = duplicate(data, size);

	if (!copy)
		return false;
	free(tag->memory);
	tag->memory = copy;
	tag->memory_size = size;
	return true;
}

bool nfc_gpd_tag_set_ndef(struct nfc_gpd_tag *tag, const uint8_t *data,
			  size_t size)
{
	uint8_t *copy = duplicate(data, size);

	if (!copy)
		return false;
	free(tag->ndef);
	tag->ndef = copy;
	tag->ndef_size = size;
	tag->has_ndef = true;
	return true;
}

bool nfc_gpd_tag_copy(struct nfc_gpd_tag *out, const struct nfc_gpd_tag *tag)
{
	*out = *tag;
	out->memory = NULL;
	out->ndef = NULL;
	if (nfc_gpd_tag_set_memory(out, tag->memory, tag->memory_size) &&
	    (!tag->has_ndef ||
	     nfc_gpd_tag_set_ndef(out, tag->ndef, tag->ndef_size)))
		return true;
	nfc_gpd_tag_free(out);
	return false;
}

/* The contactless storage cards PC/SC names in an answer to reset. */
static const struct {
	unsigned name;
	uint32_t family;
	const char *type;
} cards[] = {
    {0x0001, NFC_GPD_TAG_CLASSIC, "MIFARE Classic 1K"},
    {0x0002, NFC_GPD_TAG_CLASSIC, "MIFARE Classic 4K"},
    {0x0003, NFC_GPD_TAG_TYPE2, "MIFARE Ultralight or NTAG"},
    {0x0014, NFC_GPD_TAG_OTHER, "ICODE SLI"},
    {0x0026, NFC_GPD_TAG_CLASSIC, "MIFARE Mini"},
    {0x0030, NFC_GPD_TAG_OTHER, "Topaz or Jewel"},
    {0x0036, NFC_GPD_TAG_CLASSIC, "MIFARE Plus 2K (SL1)"},
    {0x0037, NFC_GPD_TAG_CLASSIC, "MIFARE Plus 4K (SL1)"},
    {0x0038, NFC_GPD_TAG_CLASSIC, "MIFARE Plus 2K (SL2)"},
    {0x0039, NFC_GPD_TAG_CLASSIC, "MIFARE Plus 4K (SL2)"},
    {0x003a, NFC_GPD_TAG_TYPE2, "MIFARE Ultralight C"},
    {0x003b, NFC_GPD_TAG_OTHER, "FeliCa"},
};

/* The standard a storage card follows, as PC/SC numbers them. */
static const char *standard_name(unsigned standard)
{
	switch (standard) {
	case 0x01:
	case 0x02:
	case 0x03:
		return "ISO 14443 Type A";
	case 0x05:
	case 0x06:
	case 0x07:
		return "ISO 14443 Type B";
	case 0x09:
	case 0x0a:
	case 0x0b:
	case 0x0c:
		return "ISO 15693";
	case 0x11:
		return "FeliCa";
	default:
		return "Contactless";
	}
}

/* The historical bytes of the answer to reset of a contactless tag: a
 * PC/SC reader always announces them after 3B 8n 80 01. */
static const uint8_t *contactless(const struct nfc_gpd_tag *tag, size_t *count)
{
	const uint8_t *atr = tag->atr;

	if (tag->atr_size < 5 || tag->atr_size > NFC_GPD_ATR_MAX ||
	    atr[0] != 0x3b || (atr[1] & 0xf0U) != 0x80 || atr[2] != 0x80 ||
	    atr[3] != 0x01)
		return NULL;
	*count = atr[1] & 0x0fU;
	/* The bytes announced and the check byte must be there. */
	if (tag->atr_size != 4 + *count + 1)
		return NULL;
	return atr + 4;
}

void nfc_gpd_tag_identify(struct nfc_gpd_tag *tag)
{
	/* What starts the historical bytes of a storage card: the
	 * registered identifier of the PC/SC workgroup. */
	static const uint8_t storage[] = {0x80, 0x4f, 0x0c, 0xa0,
					  0x00, 0x00, 0x03, 0x06};
	size_t count = 0;
	const uint8_t *bytes = contactless(tag, &count);
	unsigned name;

	tag->family = NFC_GPD_TAG_CONTACT;
	snprintf(tag->type, sizeof(tag->type), "Card with contacts");
	snprintf(tag->technology, sizeof(tag->technology), "ISO 7816");
	if (!bytes)
		return;
	if (count != 15 || memcmp(bytes, storage, sizeof(storage)) != 0) {
		tag->family = NFC_GPD_TAG_TYPE4;
		snprintf(tag->type, sizeof(tag->type), "ISO 14443-4 card");
		snprintf(tag->technology, sizeof(tag->technology),
			 "ISO 14443-4");
		return;
	}
	name = (unsigned)bytes[9] << 8U | bytes[10];
	snprintf(tag->technology, sizeof(tag->technology), "%s",
		 standard_name(bytes[8]));
	/* A Type A card the reader has no name for is tried as a Type 2
	 * tag, which most of them are. */
	tag->family = name == 0 && bytes[8] >= 0x01 && bytes[8] <= 0x03
			  ? NFC_GPD_TAG_TYPE2
			  : NFC_GPD_TAG_OTHER;
	snprintf(tag->type, sizeof(tag->type), "Storage card %04X", name);
	if (name == 0)
		snprintf(tag->type, sizeof(tag->type), "Storage card");
	for (size_t i = 0; i < sizeof(cards) / sizeof(cards[0]); i++) {
		if (cards[i].name != name)
			continue;
		tag->family = cards[i].family;
		snprintf(tag->type, sizeof(tag->type), "%s", cards[i].type);
	}
}

char *nfc_gpd_hex(char *out, size_t size, const uint8_t *bytes, size_t count,
		  const char *separator)
{
	size_t used = 0, gap = strlen(separator);

	if (size)
		out[0] = '\0';
	for (size_t i = 0; i < count; i++) {
		size_t needed = 2 + (i ? gap : 0);

		if (used + needed >= size)
			break;
		used += (size_t)snprintf(out + used, size - used, "%s%02X",
					 i ? separator : "", bytes[i]);
	}
	return out;
}

const char *nfc_gpd_tag_read_name(uint32_t read)
{
	switch (read) {
	case NFC_GPD_READ_DONE:
		return "read";
	case NFC_GPD_READ_PARTIAL:
		return "read in part: the tag stopped answering";
	case NFC_GPD_READ_FAILED:
		return "not read: the tag did not answer";
	default:
		return "not read: nothing is read from this kind of tag";
	}
}
