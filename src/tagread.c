/* SPDX-License-Identifier: MIT */
/* Copyright (c) 2026 Chris <goabonga@pm.me> */

#include "tagread.h"

#include <stdlib.h>
#include <string.h>

/* The bytes a Type 2 tag gives for one read: four pages of four. */
#define TYPE2_CHUNK 16
/* What is read of a Type 2 tag that announces no NDEF storage: the sixteen
 * pages of the smallest one. */
#define TYPE2_PLAIN 64
/* The byte that starts the capability container of an NDEF tag. */
#define NDEF_MAGIC 0xe1
/* The most bytes asked of a Type 4 tag in one read. */
#define TYPE4_CHUNK 0xf0U

struct link {
	nfc_gpd_transmit transmit;
	void *context;
};

/*
 * Sends a command and returns the bytes of its answer before the status
 * bytes, their number in size; NULL when the tag is gone or when it did
 * not answer 90 00.
 */
static const uint8_t *exchange(const struct link *link, const uint8_t *command,
			       size_t length, uint8_t *answer, size_t *size)
{
	size_t got = 0;

	*size = 0;
	if (link->transmit(link->context, command, length, answer, &got) != 0)
		return NULL;
	if (got < 2 || got > NFC_GPD_ANSWER_MAX || answer[got - 2] != 0x90 ||
	    answer[got - 1] != 0x00)
		return NULL;
	*size = got - 2;
	return answer;
}

/* Asks the reader for the UID of the tag it holds. */
static bool read_uid(const struct link *link, struct nfc_gpd_tag *tag)
{
	static const uint8_t get_uid[] = {0xff, 0xca, 0x00, 0x00, 0x00};
	uint8_t answer[NFC_GPD_ANSWER_MAX];
	size_t size;

	if (!exchange(link, get_uid, sizeof(get_uid), answer, &size))
		return false;
	if (size > NFC_GPD_UID_MAX)
		size = NFC_GPD_UID_MAX;
	memcpy(tag->uid, answer, size);
	tag->uid_size = size;
	return true;
}

bool nfc_gpd_type2_ndef(const uint8_t *area, size_t area_size,
			const uint8_t **message, size_t *size)
{
	size_t at = 0;

	while (at < area_size) {
		uint8_t type = area[at++];
		size_t length;

		if (type == 0x00)
			continue; /* padding */
		if (type == 0xfe || at == area_size)
			return false; /* the end of the blocks */
		length = area[at++];
		if (length == 0xff) {
			if (area_size - at < 2)
				return false;
			length = (size_t)area[at] << 8U | area[at + 1];
			at += 2;
		}
		if (length > area_size - at)
			return false;
		if (type == 0x03) {
			*message = area + at;
			*size = length;
			return true;
		}
		at += length;
	}
	return false;
}

static void read_type2(const struct link *link, struct nfc_gpd_tag *tag)
{
	uint8_t command[] = {0xff, 0xb0, 0x00, 0x00, TYPE2_CHUNK};
	uint8_t answer[NFC_GPD_ANSWER_MAX];
	uint8_t *memory = malloc(NFC_GPD_TAG_MEMORY_MAX);
	size_t wanted = TYPE2_PLAIN, got = 0, size;
	const uint8_t *message;
	bool ndef = false;

	tag->read = NFC_GPD_READ_FAILED;
	if (!memory)
		return;
	while (got < wanted) {
		/* A page is four bytes. */
		command[2] = (uint8_t)(got / 4 >> 8U);
		command[3] = (uint8_t)(got / 4 & 0xffU);
		if (!exchange(link, command, sizeof(command), answer, &size) ||
		    size != TYPE2_CHUNK)
			break;
		memcpy(memory + got, answer, TYPE2_CHUNK);
		got += TYPE2_CHUNK;
		if (got != TYPE2_CHUNK || memory[12] != NDEF_MAGIC)
			continue;
		/* The fourth page says how much there is to read, in units of
		 * eight bytes after itself, and whether writing is allowed. */
		ndef = true;
		tag->capacity = (uint32_t)memory[14] * 8;
		tag->access = (memory[15] & 0x0fU) ? NFC_GPD_ACCESS_READ_ONLY
						   : NFC_GPD_ACCESS_WRITABLE;
		wanted = TYPE2_CHUNK + tag->capacity;
		if (wanted > NFC_GPD_TAG_MEMORY_MAX) {
			wanted = NFC_GPD_TAG_MEMORY_MAX;
			tag->memory_cut = true;
		}
		/* Reads go by sixteen bytes. */
		wanted = (wanted + TYPE2_CHUNK - 1) / TYPE2_CHUNK * TYPE2_CHUNK;
	}
	if (got && nfc_gpd_tag_set_memory(tag, memory, got))
		tag->read = got < wanted && ndef ? NFC_GPD_READ_PARTIAL
						 : NFC_GPD_READ_DONE;
	if (got > TYPE2_CHUNK && ndef &&
	    nfc_gpd_type2_ndef(memory + TYPE2_CHUNK, got - TYPE2_CHUNK,
			       &message, &size))
		nfc_gpd_tag_set_ndef(tag, message, size);
	free(memory);
}

/* Selects a file of the application by its identifier. */
static bool select_file(const struct link *link, unsigned file)
{
	uint8_t command[] = {0x00,
			     0xa4,
			     0x00,
			     0x0c,
			     0x02,
			     (uint8_t)(file >> 8U),
			     (uint8_t)(file & 0xffU)};
	uint8_t answer[NFC_GPD_ANSWER_MAX];
	size_t size;

	return exchange(link, command, sizeof(command), answer, &size) != NULL;
}

/* Reads count bytes of the selected file from offset into out, at most
 * chunk at a time. Returns how many were read. */
static size_t read_file(const struct link *link, size_t offset, size_t count,
			size_t chunk, uint8_t *out)
{
	uint8_t answer[NFC_GPD_ANSWER_MAX];
	size_t got = 0;

	while (got < count) {
		size_t step = count - got < chunk ? count - got : chunk, size;
		uint8_t command[] = {
		    0x00, 0xb0, (uint8_t)((offset + got) >> 8U),
		    (uint8_t)((offset + got) & 0xffU), (uint8_t)step};

		if (offset + got > 0x7fff ||
		    !exchange(link, command, sizeof(command), answer, &size) ||
		    size != step)
			break;
		memcpy(out + got, answer, step);
		got += step;
	}
	return got;
}

static void read_type4(const struct link *link, struct nfc_gpd_tag *tag)
{
	/* The NDEF application of a Type 4 tag, by its registered name. */
	static const uint8_t select_app[] = {0x00, 0xa4, 0x04, 0x00, 0x07,
					     0xd2, 0x76, 0x00, 0x00, 0x85,
					     0x01, 0x01, 0x00};
	uint8_t answer[NFC_GPD_ANSWER_MAX], cc[15], length[2];
	uint8_t *memory;
	size_t size, chunk, most, message, got;
	unsigned file;

	/* A card without that application is none of our business. */
	tag->read = NFC_GPD_READ_DONE;
	if (!exchange(link, select_app, sizeof(select_app), answer, &size))
		return;
	tag->read = NFC_GPD_READ_PARTIAL;
	/* The capability container says where the message is, how much may
	 * be read at once and who may read. */
	if (!select_file(link, 0xe103) ||
	    read_file(link, 0, sizeof(cc), sizeof(cc), cc) != sizeof(cc) ||
	    cc[7] != 0x04 || cc[8] != 0x06)
		return;
	chunk = (size_t)cc[3] << 8U | cc[4];
	if (chunk > TYPE4_CHUNK)
		chunk = TYPE4_CHUNK;
	file = (unsigned)cc[9] << 8U | cc[10];
	most = (size_t)cc[11] << 8U | cc[12];
	tag->capacity = most > 2 ? (uint32_t)(most - 2) : 0;
	tag->access =
	    cc[14] == 0x00 ? NFC_GPD_ACCESS_WRITABLE : NFC_GPD_ACCESS_READ_ONLY;
	nfc_gpd_tag_set_memory(tag, cc, sizeof(cc));
	/* A message that is not for everyone to read is left alone. */
	if (cc[13] != 0x00) {
		tag->read = NFC_GPD_READ_DONE;
		return;
	}
	if (!chunk || !select_file(link, file) ||
	    read_file(link, 0, 2, chunk, length) != 2)
		return;
	message = (size_t)length[0] << 8U | length[1];
	if (message > NFC_GPD_TAG_MEMORY_MAX - sizeof(cc) - 2) {
		message = NFC_GPD_TAG_MEMORY_MAX - sizeof(cc) - 2;
		tag->memory_cut = true;
	}
	memory = malloc(sizeof(cc) + 2 + message);
	if (!memory)
		return;
	memcpy(memory, cc, sizeof(cc));
	memcpy(memory + sizeof(cc), length, 2);
	got = read_file(link, 2, message, chunk, memory + sizeof(cc) + 2);
	nfc_gpd_tag_set_memory(tag, memory, sizeof(cc) + 2 + got);
	if (got == message) {
		tag->read = NFC_GPD_READ_DONE;
		/* A message that was cut is not one. */
		if (!tag->memory_cut)
			nfc_gpd_tag_set_ndef(tag, memory + sizeof(cc) + 2,
					     message);
	}
	free(memory);
}

void nfc_gpd_tag_read(struct nfc_gpd_tag *tag, nfc_gpd_transmit transmit,
		      void *context)
{
	struct link link = {transmit, context};

	tag->read = NFC_GPD_READ_NONE;
	if (tag->family == NFC_GPD_TAG_CONTACT)
		return;
	if (!read_uid(&link, tag)) {
		tag->read = NFC_GPD_READ_FAILED;
		return;
	}
	if (tag->family == NFC_GPD_TAG_TYPE2)
		read_type2(&link, tag);
	else if (tag->family == NFC_GPD_TAG_TYPE4)
		read_type4(&link, tag);
}
