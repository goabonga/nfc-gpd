/* SPDX-License-Identifier: MIT */
/* Copyright (c) 2026 Chris <goabonga@pm.me> */

#include "snapshot.h"

#include <stdlib.h>
#include <string.h>

/* The least a tag takes on the wire: its numbers and the lengths of its
 * strings and of its bytes. */
#define TAG_BYTES 76

void nfc_gpd_snapshot_free(struct nfc_gpd_snapshot *snapshot)
{
	for (size_t i = 0; i < snapshot->tag_count; i++)
		nfc_gpd_tag_free(&snapshot->tags[i]);
	free(snapshot->tags);
	memset(snapshot, 0, sizeof(*snapshot));
}

static void put_devices(struct nfc_gpd_wire *w,
			const struct nfc_gpd_snapshot *snapshot)
{
	size_t mark = nfc_gpd_wire_begin(w, NFC_GPD_SECTION_DEVICES);

	nfc_gpd_put_u32(w, (uint32_t)snapshot->device_count);
	for (size_t i = 0; i < snapshot->device_count; i++) {
		const struct nfc_gpd_device *device = &snapshot->devices[i];

		nfc_gpd_put_str(w, device->name);
		nfc_gpd_put_u32(w, device->state);
		nfc_gpd_put_u64(w, device->tag);
	}
	nfc_gpd_wire_end(w, mark);
}

static void put_tags(struct nfc_gpd_wire *w,
		     const struct nfc_gpd_snapshot *snapshot)
{
	size_t mark = nfc_gpd_wire_begin(w, NFC_GPD_SECTION_TAGS);

	nfc_gpd_put_u32(w, (uint32_t)snapshot->tag_count);
	for (size_t i = 0; i < snapshot->tag_count; i++) {
		const struct nfc_gpd_tag *tag = &snapshot->tags[i];

		nfc_gpd_put_u64(w, tag->id);
		nfc_gpd_put_f64(w, tag->arrived);
		nfc_gpd_put_f64(w, tag->left);
		nfc_gpd_put_str(w, tag->reader);
		nfc_gpd_put_blob(w, tag->atr, tag->atr_size);
		nfc_gpd_put_blob(w, tag->uid, tag->uid_size);
		nfc_gpd_put_u32(w, tag->family);
		nfc_gpd_put_str(w, tag->type);
		nfc_gpd_put_str(w, tag->technology);
		nfc_gpd_put_u32(w, tag->read);
		nfc_gpd_put_u32(w, tag->access);
		nfc_gpd_put_u32(w, tag->capacity);
		nfc_gpd_put_u32(w, tag->memory_cut ? 1 : 0);
		nfc_gpd_put_blob(w, tag->memory, tag->memory_size);
		nfc_gpd_put_u32(w, tag->has_ndef ? 1 : 0);
		nfc_gpd_put_blob(w, tag->ndef, tag->ndef_size);
	}
	nfc_gpd_wire_end(w, mark);
}

void nfc_gpd_snapshot_encode(struct nfc_gpd_wire *w,
			     const struct nfc_gpd_snapshot *snapshot)
{
	size_t mark = nfc_gpd_wire_begin(w, NFC_GPD_SECTION_TIME);

	nfc_gpd_put_f64(w, snapshot->time);
	nfc_gpd_wire_end(w, mark);
	mark = nfc_gpd_wire_begin(w, NFC_GPD_SECTION_SERVICE);
	nfc_gpd_put_str(w, snapshot->service);
	nfc_gpd_wire_end(w, mark);
	if (snapshot->has_devices)
		put_devices(w, snapshot);
	if (snapshot->has_tags)
		put_tags(w, snapshot);
}

static void get_devices(struct nfc_gpd_reader *r,
			struct nfc_gpd_snapshot *snapshot)
{
	uint32_t count = nfc_gpd_get_u32(r);

	if (count > NFC_GPD_DEVICES_MAX) {
		r->failed = true;
		return;
	}
	for (size_t i = 0; i < count; i++) {
		struct nfc_gpd_device *device = &snapshot->devices[i];

		nfc_gpd_get_str(r, device->name, sizeof(device->name));
		device->state = nfc_gpd_get_u32(r);
		device->tag = nfc_gpd_get_u64(r);
	}
	snapshot->device_count = count;
}

/* Reads a blob of at most most bytes into room that holds them. */
static void get_bytes(struct nfc_gpd_reader *r, uint8_t *out, size_t *size,
		      size_t most)
{
	size_t length;
	const uint8_t *in = nfc_gpd_get_blob(r, &length);

	*size = 0;
	if (length > most) {
		r->failed = true;
		return;
	}
	if (in)
		memcpy(out, in, length);
	*size = length;
}

static void get_tag(struct nfc_gpd_reader *r, struct nfc_gpd_tag *tag)
{
	const uint8_t *bytes;
	size_t size;
	bool has_ndef;

	tag->id = nfc_gpd_get_u64(r);
	tag->arrived = nfc_gpd_get_f64(r);
	tag->left = nfc_gpd_get_f64(r);
	nfc_gpd_get_str(r, tag->reader, sizeof(tag->reader));
	get_bytes(r, tag->atr, &tag->atr_size, sizeof(tag->atr));
	get_bytes(r, tag->uid, &tag->uid_size, sizeof(tag->uid));
	tag->family = nfc_gpd_get_u32(r);
	nfc_gpd_get_str(r, tag->type, sizeof(tag->type));
	nfc_gpd_get_str(r, tag->technology, sizeof(tag->technology));
	tag->read = nfc_gpd_get_u32(r);
	tag->access = nfc_gpd_get_u32(r);
	tag->capacity = nfc_gpd_get_u32(r);
	tag->memory_cut = nfc_gpd_get_u32(r) != 0;
	bytes = nfc_gpd_get_blob(r, &size);
	if (size > NFC_GPD_TAG_MEMORY_MAX ||
	    !nfc_gpd_tag_set_memory(tag, bytes, size))
		r->failed = true;
	has_ndef = nfc_gpd_get_u32(r) != 0;
	bytes = nfc_gpd_get_blob(r, &size);
	if (size > NFC_GPD_TAG_MEMORY_MAX || (size && !has_ndef) ||
	    (has_ndef && !nfc_gpd_tag_set_ndef(tag, bytes, size)))
		r->failed = true;
}

static void get_tags(struct nfc_gpd_reader *r,
		     struct nfc_gpd_snapshot *snapshot)
{
	uint32_t count = nfc_gpd_get_u32(r);

	if (count > NFC_GPD_TAGS_MAX || (size_t)count * TAG_BYTES > r->left) {
		r->failed = true;
		return;
	}
	snapshot->tags = calloc(count ? count : 1, sizeof(*snapshot->tags));
	if (!snapshot->tags) {
		r->failed = true;
		return;
	}
	for (size_t i = 0; i < count && !r->failed; i++) {
		/* The tag is counted first, so that a failure releases it. */
		snapshot->tag_count = i + 1;
		get_tag(r, &snapshot->tags[i]);
	}
}

bool nfc_gpd_snapshot_decode(struct nfc_gpd_snapshot *snapshot,
			     const void *data, size_t size)
{
	struct nfc_gpd_reader r, sub;
	uint32_t tag;
	bool ok = true;

	memset(snapshot, 0, sizeof(*snapshot));
	nfc_gpd_reader_init(&r, data, size);
	while (ok && nfc_gpd_get_section(&r, &tag, &sub)) {
		if (tag == NFC_GPD_SECTION_TIME) {
			snapshot->time = nfc_gpd_get_f64(&sub);
		} else if (tag == NFC_GPD_SECTION_SERVICE) {
			nfc_gpd_get_str(&sub, snapshot->service,
					sizeof(snapshot->service));
		} else if (tag == NFC_GPD_SECTION_DEVICES &&
			   !snapshot->has_devices) {
			get_devices(&sub, snapshot);
			snapshot->has_devices = !sub.failed;
		} else if (tag == NFC_GPD_SECTION_TAGS && !snapshot->has_tags) {
			get_tags(&sub, snapshot);
			snapshot->has_tags = !sub.failed;
		}
		ok = !sub.failed;
	}
	if (!ok || r.failed) {
		nfc_gpd_snapshot_free(snapshot);
		return false;
	}
	return true;
}

const struct nfc_gpd_tag *
nfc_gpd_snapshot_tag(const struct nfc_gpd_snapshot *snapshot, uint64_t id)
{
	for (size_t i = 0; id && i < snapshot->tag_count; i++)
		if (snapshot->tags[i].id == id)
			return &snapshot->tags[i];
	return NULL;
}
