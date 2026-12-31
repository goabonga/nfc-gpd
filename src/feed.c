/* SPDX-License-Identifier: MIT */
/* Copyright (c) 2026 Chris <goabonga@pm.me> */

#include "feed.h"

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* The longest line of a feed: the memory of a tag in hexadecimal. */
#define LINE_MAX_BYTES (2 * NFC_GPD_TAG_MEMORY_MAX + 512)

enum content { PLAIN, TYPE2, TYPE4, BUSY, SILENT };

/* A reader of the feed and the tag on it. */
struct fed {
	struct nfc_gpd_seen seen;
	/* The line of its tag at the scan before, to tell a change. */
	char *line;
	uint8_t uid[NFC_GPD_UID_MAX];
	size_t uid_size;
	enum content content;
	/* The pages of a Type 2 tag, or the NDEF file of a Type 4 tag. */
	uint8_t *data;
	size_t data_size;
};

struct feed {
	char *path;
	struct fed readers[NFC_GPD_DEVICES_MAX];
	size_t count;
	/* The reader whose tag is being talked to, and the file of a Type
	 * 4 tag that is selected. */
	struct fed *open;
	unsigned selected;
};

static void drop_tag(struct fed *reader)
{
	free(reader->data);
	reader->data = NULL;
	reader->data_size = 0;
	reader->uid_size = 0;
	reader->content = PLAIN;
	reader->seen.atr_size = 0;
	reader->seen.state = NFC_GPD_DEVICE_EMPTY;
}

static void drop_reader(struct fed *reader)
{
	drop_tag(reader);
	free(reader->line);
	memset(reader, 0, sizeof(*reader));
}

static int digit(char c)
{
	if (c >= '0' && c <= '9')
		return c - '0';
	if (c >= 'a' && c <= 'f')
		return c - 'a' + 10;
	if (c >= 'A' && c <= 'F')
		return c - 'A' + 10;
	return -1;
}

/* Reads the hexadecimal word at *text into out, at most most bytes, and
 * moves *text past it. Returns false for anything else than pairs. */
static bool hex(const char **text, uint8_t *out, size_t most, size_t *size)
{
	const char *p = *text;

	*size = 0;
	while (*p == ' ')
		p++;
	while (*p && *p != ' ') {
		int high = digit(p[0]), low = high < 0 ? -1 : digit(p[1]);

		if (low < 0 || *size == most)
			return false;
		out[(*size)++] =
		    (uint8_t)((unsigned)high << 4U | (unsigned)low);
		p += 2;
	}
	*text = p;
	return true;
}

/* Whether the word at *text is word; moves *text past it when it is. */
static bool word(const char **text, const char *word)
{
	const char *p = *text;
	size_t length = strlen(word);

	while (*p == ' ')
		p++;
	if (strncmp(p, word, length) != 0 || (p[length] && p[length] != ' '))
		return false;
	*text = p + length;
	return true;
}

/* Puts the tag a line describes on a reader. A line that cannot be read
 * leaves the reader empty. */
static void put_tag(struct fed *reader, const char *text)
{
	uint8_t *data = malloc(NFC_GPD_TAG_MEMORY_MAX);
	size_t size = 0;

	drop_tag(reader);
	if (!data ||
	    !hex(&text, reader->seen.atr, sizeof(reader->seen.atr),
		 &reader->seen.atr_size) ||
	    !hex(&text, reader->uid, sizeof(reader->uid), &reader->uid_size)) {
		free(data);
		drop_tag(reader);
		return;
	}
	reader->seen.state = NFC_GPD_DEVICE_TAG;
	if (word(&text, "type2"))
		reader->content = TYPE2;
	else if (word(&text, "type4"))
		reader->content = TYPE4;
	else if (word(&text, "busy"))
		reader->content = BUSY;
	else if (word(&text, "silent"))
		reader->content = SILENT;
	if ((reader->content == TYPE2 || reader->content == TYPE4) &&
	    hex(&text, data, NFC_GPD_TAG_MEMORY_MAX, &size)) {
		reader->data = data;
		reader->data_size = size;
		return;
	}
	free(data);
}

static struct fed *find(struct feed *feed, const char *name)
{
	for (size_t i = 0; i < feed->count; i++)
		if (strcmp(feed->readers[i].seen.name, name) == 0)
			return &feed->readers[i];
	return NULL;
}

/* Notes what is on a reader now: its count of events goes up when it is
 * not what was there at the scan before. */
static void settle(struct fed *reader, const char *line)
{
	size_t length = strlen(line);
	char *copy;

	if (reader->line && strcmp(reader->line, line) == 0)
		return;
	copy = malloc(length + 1);
	if (copy)
		memcpy(copy, line, length + 1);
	if (reader->line || line[0])
		reader->seen.events++;
	free(reader->line);
	reader->line = copy;
	if (line[0])
		put_tag(reader, line);
	else
		drop_tag(reader);
}

static void feed_scan(void *state, struct nfc_gpd_scan *out)
{
	struct feed *feed = state;
	bool listed[NFC_GPD_DEVICES_MAX] = {false}, tagged = false;
	struct fed *reader = NULL;
	FILE *f = fopen(feed->path, "r");
	char *line = malloc(LINE_MAX_BYTES);
	size_t kept = 0;

	memset(out, 0, sizeof(*out));
	feed->open = NULL;
	if (!f || !line)
		snprintf(out->service, sizeof(out->service),
			 "the feed cannot be read: %s",
			 f ? strerror(ENOMEM) : strerror(errno));
	while (f && line && fgets(line, LINE_MAX_BYTES, f)) {
		const char *text = line;

		for (char *end = line; *end; end++) {
			if (*end == '\r' || *end == '\n') {
				*end = '\0';
				break;
			}
		}
		if (word(&text, "service")) {
			snprintf(out->service, sizeof(out->service), "%s",
				 text + (*text == ' '));
		} else if (word(&text, "reader") && *text == ' ') {
			/* The reader before had no tag line. */
			if (reader && !tagged)
				settle(reader, "");
			tagged = false;
			reader = find(feed, text + 1);
			if (!reader && feed->count < NFC_GPD_DEVICES_MAX) {
				reader = &feed->readers[feed->count++];
				memset(reader, 0, sizeof(*reader));
				snprintf(reader->seen.name,
					 sizeof(reader->seen.name), "%s",
					 text + 1);
			}
			if (reader)
				listed[reader - feed->readers] = true;
		} else if (word(&text, "tag") && reader && !tagged) {
			settle(reader, text);
			tagged = true;
		}
	}
	if (reader && !tagged)
		settle(reader, "");
	if (f)
		fclose(f);
	free(line);
	/* The readers the file no longer lists are unplugged. */
	for (size_t i = 0; i < feed->count; i++) {
		if (!listed[i]) {
			drop_reader(&feed->readers[i]);
			continue;
		}
		if (kept != i) {
			feed->readers[kept] = feed->readers[i];
			memset(&feed->readers[i], 0, sizeof(feed->readers[i]));
		}
		kept++;
	}
	feed->count = out->service[0] ? 0 : kept;
	if (out->service[0])
		for (size_t i = 0; i < kept; i++)
			drop_reader(&feed->readers[i]);
	for (size_t i = 0; i < feed->count; i++)
		out->seen[out->count++] = feed->readers[i].seen;
}

static int feed_open(void *state, const char *name)
{
	struct feed *feed = state;
	struct fed *reader = find(feed, name);

	if (!reader || reader->seen.state != NFC_GPD_DEVICE_TAG)
		return ENODEV;
	if (reader->content == BUSY)
		return EBUSY;
	feed->open = reader;
	feed->selected = 0;
	return 0;
}

static void feed_close(void *state)
{
	((struct feed *)state)->open = NULL;
}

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

/* What a Type 4 tag answers; its capability container names the file E104
 * and allows it to be read and written. */
static int type4(struct feed *feed, const uint8_t *command, size_t length,
		 uint8_t *answer, size_t *size)
{
	const struct fed *reader = feed->open;
	size_t most = reader->data_size + 2, at, count;
	uint8_t file[NFC_GPD_TAG_MEMORY_MAX + 2];
	uint8_t cc[] = {0x00, 0x0f, 0x20, 0x00, 0x3b, 0x00, 0x34, 0x04,
			0x06, 0xe1, 0x04, 0x20, 0x00, 0x00, 0x00};

	if (command[1] == 0xa4 && command[2] == 0x04)
		return reply(answer, size, NULL, 0, 0x9000);
	if (command[1] == 0xa4 && length >= 7) {
		feed->selected = (unsigned)command[5] << 8U | command[6];
		return reply(answer, size, NULL, 0,
			     feed->selected == 0xe103 ||
				     feed->selected == 0xe104
				 ? 0x9000
				 : 0x6a82);
	}
	if (command[1] != 0xb0)
		return reply(answer, size, NULL, 0, 0x6d00);
	at = (size_t)command[2] << 8U | command[3];
	count = command[4];
	if (feed->selected == 0xe103)
		return at + count > sizeof(cc)
			   ? reply(answer, size, NULL, 0, 0x6b00)
			   : reply(answer, size, cc + at, count, 0x9000);
	file[0] = (uint8_t)(reader->data_size >> 8U);
	file[1] = (uint8_t)(reader->data_size & 0xffU);
	if (reader->data_size)
		memcpy(file + 2, reader->data, reader->data_size);
	if (feed->selected != 0xe104 || at + count > most)
		return reply(answer, size, NULL, 0, 0x6b00);
	return reply(answer, size, file + at, count, 0x9000);
}

static int feed_transmit(void *state, const uint8_t *command, size_t length,
			 uint8_t *answer, size_t *size)
{
	struct feed *feed = state;
	const struct fed *reader = feed->open;

	*size = 0;
	if (!reader || reader->content == SILENT)
		return EIO;
	if (length < 5)
		return reply(answer, size, NULL, 0, 0x6700);
	if (command[0] == 0xff && command[1] == 0xca)
		return reply(answer, size, reader->uid, reader->uid_size,
			     0x9000);
	if (command[0] == 0xff && command[1] == 0xb0 &&
	    reader->content == TYPE2) {
		size_t at = ((size_t)command[2] << 8U | command[3]) * 4;

		if (at + command[4] > reader->data_size)
			return reply(answer, size, NULL, 0, 0x6300);
		return reply(answer, size, reader->data + at, command[4],
			     0x9000);
	}
	if (command[0] == 0x00 && reader->content == TYPE4)
		return type4(feed, command, length, answer, size);
	return reply(answer, size, NULL, 0, 0x6a81);
}

static void feed_free(void *state)
{
	struct feed *feed = state;

	for (size_t i = 0; i < feed->count; i++)
		drop_reader(&feed->readers[i]);
	free(feed->path);
	free(feed);
}

int nfc_gpd_feed_open(struct nfc_gpd_backend *backend, const char *path)
{
	struct feed *feed = calloc(1, sizeof(*feed));
	size_t length = strlen(path);

	if (feed)
		feed->path = malloc(length + 1);
	if (!feed || !feed->path) {
		free(feed);
		return ENOMEM;
	}
	memcpy(feed->path, path, length + 1);
	backend->state = feed;
	backend->scan = feed_scan;
	backend->open = feed_open;
	backend->transmit = feed_transmit;
	backend->close = feed_close;
	backend->free = feed_free;
	return 0;
}
