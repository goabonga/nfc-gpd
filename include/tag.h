/* SPDX-License-Identifier: MIT */
/* Copyright (c) 2026 Chris <goabonga@pm.me> */

#ifndef NFC_GPD_TAG_H
#define NFC_GPD_TAG_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define NFC_GPD_NAME_MAX 128
#define NFC_GPD_ATR_MAX 36
#define NFC_GPD_UID_MAX 16
/* The most bytes read from the memory of a tag. */
#define NFC_GPD_TAG_MEMORY_MAX 8192

/* How a tag is talked to, which says what can be read from it. */
enum nfc_gpd_tag_family {
	/* A contactless tag of a kind that is named at most. */
	NFC_GPD_TAG_OTHER = 0,
	/* NFC Forum Type 2: MIFARE Ultralight, NTAG. */
	NFC_GPD_TAG_TYPE2 = 1,
	/* ISO 14443-4, which an NFC Forum Type 4 tag is. */
	NFC_GPD_TAG_TYPE4 = 2,
	/* MIFARE Classic and Plus: sectors behind keys, left alone. */
	NFC_GPD_TAG_CLASSIC = 3,
	/* A card with contacts: never read. */
	NFC_GPD_TAG_CONTACT = 4,
};

/* How far the reading of a tag went. */
enum nfc_gpd_tag_read {
	/* Nothing is read from this kind of tag. */
	NFC_GPD_READ_NONE = 0,
	/* What the tag gives openly was read. */
	NFC_GPD_READ_DONE = 1,
	/* The tag stopped answering before the end. */
	NFC_GPD_READ_PARTIAL = 2,
	/* The tag could not be talked to. */
	NFC_GPD_READ_FAILED = 3,
};

/* Whether the NDEF message of a tag may be replaced. */
enum nfc_gpd_tag_access {
	NFC_GPD_ACCESS_UNKNOWN = 0,
	NFC_GPD_ACCESS_WRITABLE = 1,
	NFC_GPD_ACCESS_READ_ONLY = 2,
};

/* A tag a reader saw. */
struct nfc_gpd_tag {
	/* Its rank among the tags of the session, from 1. */
	uint64_t id;
	/* Seconds since the epoch at which it came and left; left is 0
	 * while it is on the reader. */
	double arrived, left;
	size_t atr_size;
	size_t uid_size;
	/* The memory that was read; whether there was more than is kept. */
	uint8_t *memory;
	size_t memory_size;
	/* The NDEF message, which may be empty. */
	uint8_t *ndef;
	size_t ndef_size;
	uint32_t family; /* enum nfc_gpd_tag_family */
	uint32_t read;	 /* enum nfc_gpd_tag_read */
	uint32_t access; /* enum nfc_gpd_tag_access */
	/* The bytes the tag announces for an NDEF message, 0 when it
	 * announces none. */
	uint32_t capacity;
	bool memory_cut;
	bool has_ndef;
	uint8_t uid[NFC_GPD_UID_MAX];
	/* The answer to reset the reader made for it. */
	uint8_t atr[NFC_GPD_ATR_MAX];
	char type[64];
	char technology[64];
	char reader[NFC_GPD_NAME_MAX];
};

/* Releases the memory and the message of a tag, and zeroes it. */
void nfc_gpd_tag_free(struct nfc_gpd_tag *tag);

/* Makes out a copy of tag; false, with out empty, when out of memory. */
bool nfc_gpd_tag_copy(struct nfc_gpd_tag *out, const struct nfc_gpd_tag *tag);

/* Replaces the memory or the message of a tag by a copy of size bytes;
 * false when out of memory. */
bool nfc_gpd_tag_set_memory(struct nfc_gpd_tag *tag, const uint8_t *data,
			    size_t size);
bool nfc_gpd_tag_set_ndef(struct nfc_gpd_tag *tag, const uint8_t *data,
			  size_t size);

/*
 * Names a tag from its answer to reset: fills in family, type and
 * technology. PC/SC readers make that answer up for a contactless tag, and
 * say in it what the tag is.
 */
void nfc_gpd_tag_identify(struct nfc_gpd_tag *tag);

/* Writes bytes as hexadecimal pairs, with separator between them (which
 * may be empty). Returns out. */
char *nfc_gpd_hex(char *out, size_t size, const uint8_t *bytes, size_t count,
		  const char *separator);

/* A sentence for each enum nfc_gpd_tag_read. */
const char *nfc_gpd_tag_read_name(uint32_t read);

#endif /* NFC_GPD_TAG_H */
