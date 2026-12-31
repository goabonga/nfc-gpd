/* SPDX-License-Identifier: MIT */
/* Copyright (c) 2026 Chris <goabonga@pm.me> */

#include "ndef.h"

#include <stdio.h>
#include <string.h>

/* The flags of the first byte of a record. */
#define FLAG_MESSAGE_END 0x40U
#define FLAG_CHUNK 0x20U
#define FLAG_SHORT 0x10U
#define FLAG_ID 0x08U
#define TNF_MASK 0x07U

/* What the first byte of the payload of a URI record stands for. */
static const char *const uri_prefixes[] = {
    "",
    "http://www.",
    "https://www.",
    "http://",
    "https://",
    "tel:",
    "mailto:",
    "ftp://anonymous:anonymous@",
    "ftp://ftp.",
    "ftps://",
    "sftp://",
    "smb://",
    "nfs://",
    "ftp://",
    "dav://",
    "news:",
    "telnet://",
    "imap:",
    "rtsp://",
    "urn:",
    "pop:",
    "sip:",
    "sips:",
    "tftp:",
    "btspp://",
    "btl2cap://",
    "btgoep://",
    "tcpobex://",
    "irdaobex://",
    "file://",
    "urn:epc:id:",
    "urn:epc:tag:",
    "urn:epc:pat:",
    "urn:epc:raw:",
    "urn:epc:",
    "urn:nfc:",
};

#define URI_PREFIXES (sizeof(uri_prefixes) / sizeof(uri_prefixes[0]))

/* A text being written; cut is set once something did not fit. */
struct text {
	char *out;
	size_t size, used;
	bool cut;
};

/* Appends a code point as UTF-8, a space for a line break or a tab, a
 * question mark for what a terminal must not be sent. */
static void put_codepoint(struct text *t, unsigned long cp)
{
	char utf8[4];
	size_t n;

	if (cp == '\n' || cp == '\r' || cp == '\t')
		cp = ' ';
	else if (cp < 0x20 || (cp >= 0x7f && cp < 0xa0) || cp > 0x10ffff ||
		 (cp >= 0xd800 && cp <= 0xdfff))
		cp = '?';
	if (cp < 0x80) {
		utf8[0] = (char)cp;
		n = 1;
	} else if (cp < 0x800) {
		utf8[0] = (char)(0xc0U | (cp >> 6U));
		utf8[1] = (char)(0x80U | (cp & 0x3fU));
		n = 2;
	} else if (cp < 0x10000) {
		utf8[0] = (char)(0xe0U | (cp >> 12U));
		utf8[1] = (char)(0x80U | ((cp >> 6U) & 0x3fU));
		utf8[2] = (char)(0x80U | (cp & 0x3fU));
		n = 3;
	} else {
		utf8[0] = (char)(0xf0U | (cp >> 18U));
		utf8[1] = (char)(0x80U | ((cp >> 12U) & 0x3fU));
		utf8[2] = (char)(0x80U | ((cp >> 6U) & 0x3fU));
		utf8[3] = (char)(0x80U | (cp & 0x3fU));
		n = 4;
	}
	if (t->cut || t->used + n >= t->size) {
		t->cut = true;
		return;
	}
	memcpy(t->out + t->used, utf8, n);
	t->used += n;
	t->out[t->used] = '\0';
}

/* Appends UTF-8 bytes, a question mark for each byte that is not part of a
 * well-formed character. */
static void put_utf8(struct text *t, const uint8_t *in, size_t size)
{
	size_t i = 0;

	while (i < size) {
		unsigned long cp = in[i], least = 0;
		size_t more = 0;

		if (cp >= 0xf0 && cp < 0xf8) {
			more = 3;
			cp &= 0x07U;
			least = 0x10000;
		} else if (cp >= 0xe0 && cp < 0xf0) {
			more = 2;
			cp &= 0x0fU;
			least = 0x800;
		} else if (cp >= 0xc0 && cp < 0xe0) {
			more = 1;
			cp &= 0x1fU;
			least = 0x80;
		} else if (cp >= 0x80) {
			cp = 0;
		}
		if (more > size - i - 1) {
			cp = 0;
			more = 0;
		}
		for (size_t k = 1; k <= more; k++) {
			if ((in[i + k] & 0xc0U) != 0x80U) {
				cp = 0;
				more = 0;
				break;
			}
			cp = cp << 6U | (in[i + k] & 0x3fU);
		}
		/* An overlong form is not the character it claims to be. */
		if (more && cp < least) {
			cp = 0;
			more = 0;
		}
		put_codepoint(t, cp);
		i += 1 + more;
	}
}

/* Appends UTF-16 text: big-endian unless a byte order mark says
 * otherwise. */
static void put_utf16(struct text *t, const uint8_t *in, size_t size)
{
	bool little = false;
	size_t i = 0;

	if (size >= 2 && in[0] == 0xff && in[1] == 0xfe) {
		little = true;
		i = 2;
	} else if (size >= 2 && in[0] == 0xfe && in[1] == 0xff) {
		i = 2;
	}
	for (; i + 1 < size; i += 2) {
		unsigned long unit =
		    little ? (unsigned long)in[i + 1] << 8U | in[i]
			   : (unsigned long)in[i] << 8U | in[i + 1];

		if (unit >= 0xd800 && unit < 0xdc00 && i + 3 < size) {
			unsigned long low =
			    little ? (unsigned long)in[i + 3] << 8U | in[i + 2]
				   : (unsigned long)in[i + 2] << 8U | in[i + 3];

			if (low >= 0xdc00 && low < 0xe000) {
				unit = 0x10000 + ((unit - 0xd800) << 10U) +
				       (low - 0xdc00);
				i += 2;
			}
		}
		put_codepoint(t, unit);
	}
	/* A byte left alone is half a character. */
	if (i < size)
		put_codepoint(t, 0);
}

/* Copies bytes that must be printable ASCII, as the types and the language
 * codes are. */
static void put_ascii(char *out, size_t size, const uint8_t *in, size_t length)
{
	size_t n = length < size - 1 ? length : size - 1;

	for (size_t i = 0; i < n; i++)
		out[i] = in[i] > 0x20 && in[i] < 0x7f ? (char)in[i] : '?';
	out[n] = '\0';
}

static void read_text(struct nfc_gpd_ndef_record *record)
{
	struct text t = {record->text, sizeof(record->text), 0, false};
	const uint8_t *p = record->payload;
	size_t language;

	if (!record->payload_size)
		return;
	language = p[0] & 0x3fU;
	if (1 + language > record->payload_size)
		return;
	record->kind = NFC_GPD_NDEF_TEXT;
	put_ascii(record->language, sizeof(record->language), p + 1, language);
	if (p[0] & 0x80U)
		put_utf16(&t, p + 1 + language,
			  record->payload_size - 1 - language);
	else
		put_utf8(&t, p + 1 + language,
			 record->payload_size - 1 - language);
	record->cut = t.cut;
}

static void read_uri(struct nfc_gpd_ndef_record *record)
{
	struct text t = {record->text, sizeof(record->text), 0, false};
	const uint8_t *p = record->payload;
	const char *prefix;

	if (!record->payload_size)
		return;
	record->kind = NFC_GPD_NDEF_URI;
	prefix = p[0] < URI_PREFIXES ? uri_prefixes[p[0]] : "";
	put_utf8(&t, (const uint8_t *)prefix, strlen(prefix));
	put_utf8(&t, p + 1, record->payload_size - 1);
	record->cut = t.cut;
}

static bool fail(struct nfc_gpd_ndef *out, const char *error)
{
	out->error = error;
	return false;
}

bool nfc_gpd_ndef_parse(const uint8_t *data, size_t size,
			struct nfc_gpd_ndef *out)
{
	size_t at = 0;
	bool ended = false;

	out->count = 0;
	out->more = false;
	out->error = NULL;
	if (!size)
		return fail(out, "the message is empty");
	while (!ended) {
		struct nfc_gpd_ndef_record *record;
		size_t type_size, id_size = 0, payload_size;
		uint8_t flags;

		if (size - at < 2)
			return fail(out, "a record is cut short");
		flags = data[at++];
		type_size = data[at++];
		if (flags & FLAG_CHUNK)
			return fail(out, "chunked records are not read");
		if (flags & FLAG_SHORT) {
			if (size - at < 1)
				return fail(out, "a record is cut short");
			payload_size = data[at++];
		} else {
			if (size - at < 4)
				return fail(out, "a record is cut short");
			payload_size = (size_t)data[at] << 24U |
				       (size_t)data[at + 1] << 16U |
				       (size_t)data[at + 2] << 8U |
				       (size_t)data[at + 3];
			at += 4;
		}
		if (flags & FLAG_ID) {
			if (size - at < 1)
				return fail(out, "a record is cut short");
			id_size = data[at++];
		}
		if (type_size > size - at || id_size > size - at - type_size ||
		    payload_size > size - at - type_size - id_size)
			return fail(out, "a record is longer than the message");
		ended = flags & FLAG_MESSAGE_END;
		if (out->count == NFC_GPD_NDEF_RECORDS_MAX) {
			out->more = true;
			at += type_size + id_size + payload_size;
			if (!ended && at == size)
				return fail(out, "the message has no end");
			continue;
		}
		record = &out->records[out->count++];
		memset(record, 0, sizeof(*record));
		record->kind = NFC_GPD_NDEF_OTHER;
		record->tnf = flags & TNF_MASK;
		put_ascii(record->type, sizeof(record->type), data + at,
			  type_size);
		record->payload = data + at + type_size + id_size;
		record->payload_size = payload_size;
		if (record->tnf == NFC_GPD_TNF_WELL_KNOWN && type_size == 1 &&
		    data[at] == 'T')
			read_text(record);
		else if (record->tnf == NFC_GPD_TNF_WELL_KNOWN &&
			 type_size == 1 && data[at] == 'U')
			read_uri(record);
		at += type_size + id_size + payload_size;
		if (!ended && at == size)
			return fail(out, "the message has no end");
	}
	return true;
}

void nfc_gpd_ndef_describe(const struct nfc_gpd_ndef_record *record, char *out,
			   size_t size)
{
	static const char *const formats[] = {
	    [NFC_GPD_TNF_EMPTY] = "Empty",
	    [NFC_GPD_TNF_WELL_KNOWN] = "Well-known",
	    [NFC_GPD_TNF_MIME] = "MIME",
	    [NFC_GPD_TNF_ABSOLUTE_URI] = "Absolute URI",
	    [NFC_GPD_TNF_EXTERNAL] = "External",
	    [NFC_GPD_TNF_UNKNOWN] = "Unknown",
	    [NFC_GPD_TNF_UNCHANGED] = "Unchanged",
	    [NFC_GPD_TNF_RESERVED] = "Reserved",
	};

	if (record->kind == NFC_GPD_NDEF_TEXT)
		snprintf(out, size, "Text");
	else if (record->kind == NFC_GPD_NDEF_URI)
		snprintf(out, size, "URI");
	else if (record->type[0])
		snprintf(out, size, "%s %s", formats[record->tnf & TNF_MASK],
			 record->type);
	else
		snprintf(out, size, "%s", formats[record->tnf & TNF_MASK]);
}
