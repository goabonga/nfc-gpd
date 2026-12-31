/* SPDX-License-Identifier: MIT */
/* Copyright (c) 2026 Chris <goabonga@pm.me> */

#ifndef NFC_GPD_NDEF_H
#define NFC_GPD_NDEF_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* The records kept of a message; a message holding more says so. */
#define NFC_GPD_NDEF_RECORDS_MAX 32
/* The bytes kept of a text or of a URI, its end included. */
#define NFC_GPD_NDEF_TEXT_MAX 1024

/* The type name formats of a record (its TNF field). */
enum nfc_gpd_ndef_tnf {
	NFC_GPD_TNF_EMPTY = 0,
	NFC_GPD_TNF_WELL_KNOWN = 1,
	NFC_GPD_TNF_MIME = 2,
	NFC_GPD_TNF_ABSOLUTE_URI = 3,
	NFC_GPD_TNF_EXTERNAL = 4,
	NFC_GPD_TNF_UNKNOWN = 5,
	NFC_GPD_TNF_UNCHANGED = 6,
	NFC_GPD_TNF_RESERVED = 7,
};

enum nfc_gpd_ndef_kind {
	/* A well-known text record: language and text are filled in. */
	NFC_GPD_NDEF_TEXT,
	/* A well-known URI record: text holds the whole URI. */
	NFC_GPD_NDEF_URI,
	/* Anything else, known by its type and its payload. */
	NFC_GPD_NDEF_OTHER,
};

struct nfc_gpd_ndef_record {
	enum nfc_gpd_ndef_kind kind;
	uint8_t tnf;
	/* The type as the record names it, made printable. */
	char type[128];
	/* The language code of a text record. */
	char language[64];
	/* The text or the URI, as printable UTF-8 on one line. */
	char text[NFC_GPD_NDEF_TEXT_MAX];
	/* Whether text had to be cut to fit. */
	bool cut;
	/* The payload, in the message that was parsed. */
	const uint8_t *payload;
	size_t payload_size;
};

struct nfc_gpd_ndef {
	struct nfc_gpd_ndef_record records[NFC_GPD_NDEF_RECORDS_MAX];
	size_t count;
	/* Whether the message holds more records than were kept. */
	bool more;
	/* NULL, or what is wrong with the message. */
	const char *error;
};

/*
 * Reads the records of an NDEF message. Returns false, with error set, for
 * a message that is cut short or malformed; the records read before the
 * damage are kept. The records point into data.
 */
bool nfc_gpd_ndef_parse(const uint8_t *data, size_t size,
			struct nfc_gpd_ndef *out);

/* "Text", "URI", or how the type of another record is named: "MIME
 * text/plain", "Well-known Sp", "External example.com:x", "Empty"... */
void nfc_gpd_ndef_describe(const struct nfc_gpd_ndef_record *record, char *out,
			   size_t size);

#endif /* NFC_GPD_NDEF_H */
