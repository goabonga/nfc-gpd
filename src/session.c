/* SPDX-License-Identifier: MIT */
/* Copyright (c) 2026 Chris <goabonga@pm.me> */

#include "session.h"

#include <string.h>

void nfc_gpd_session_init(struct nfc_gpd_session *session, FILE *log)
{
	memset(session, 0, sizeof(*session));
	session->log = log;
}

void nfc_gpd_session_free(struct nfc_gpd_session *session)
{
	for (size_t i = 0; i < session->tag_count; i++)
		nfc_gpd_tag_free(&session->tags[i]);
	memset(session, 0, sizeof(*session));
}

static struct nfc_gpd_tag *find_tag(struct nfc_gpd_session *session,
				    uint64_t id)
{
	for (size_t i = 0; id && i < session->tag_count; i++)
		if (session->tags[i].id == id)
			return &session->tags[i];
	return NULL;
}

static void drop_tag(struct nfc_gpd_session *session, size_t index)
{
	nfc_gpd_tag_free(&session->tags[index]);
	memmove(&session->tags[index], &session->tags[index + 1],
		(session->tag_count - index - 1) * sizeof(session->tags[0]));
	session->tag_count--;
	memset(&session->tags[session->tag_count], 0, sizeof(session->tags[0]));
}

/* Talks to the tag on its reader and reads what it gives. */
static void read_tag(struct nfc_gpd_tag *tag,
		     const struct nfc_gpd_backend *backend)
{
	if (tag->family == NFC_GPD_TAG_CONTACT) {
		tag->read = NFC_GPD_READ_NONE;
		return;
	}
	if (backend->open(backend->state, tag->reader) != 0) {
		tag->read = NFC_GPD_READ_FAILED;
		return;
	}
	nfc_gpd_tag_read(tag, backend->transmit, backend->state);
	backend->close(backend->state);
}

/* Notes the tag that came on a reader and reads it. Returns its id. */
static uint64_t arrive(struct nfc_gpd_session *session,
		       const struct nfc_gpd_backend *backend,
		       const struct nfc_gpd_seen *seen, double now)
{
	struct nfc_gpd_tag *tag;

	if (session->tag_count == NFC_GPD_TAGS_MAX) {
		size_t oldest = 0;

		for (size_t i = 0; i < session->tag_count; i++) {
			if (session->tags[i].left != 0) {
				oldest = i;
				break;
			}
		}
		drop_tag(session, oldest);
	}
	tag = &session->tags[session->tag_count++];
	memset(tag, 0, sizeof(*tag));
	tag->id = ++session->last_id;
	tag->arrived = now;
	memcpy(tag->reader, seen->name, sizeof(tag->reader));
	tag->atr_size = seen->atr_size < sizeof(tag->atr) ? seen->atr_size : 0;
	memcpy(tag->atr, seen->atr, tag->atr_size);
	nfc_gpd_tag_identify(tag);
	read_tag(tag, backend);
	return tag->id;
}

static void leave(struct nfc_gpd_session *session, uint64_t id, double now)
{
	struct nfc_gpd_tag *tag = find_tag(session, id);

	if (tag && tag->left == 0)
		tag->left = now;
}

/* Whether what a reader holds is what it held at the look before. */
static bool same_tag(const struct nfc_gpd_slot *old,
		     const struct nfc_gpd_seen *seen)
{
	return old && old->tag && seen->state == NFC_GPD_DEVICE_TAG &&
	       old->seen.events == seen->events &&
	       old->seen.atr_size == seen->atr_size &&
	       memcmp(old->seen.atr, seen->atr, seen->atr_size) == 0;
}

/* Tries once more a tag that stays on its reader without having answered.
 * Returns whether it was tried. */
static bool retry(struct nfc_gpd_session *session, struct nfc_gpd_slot *slot,
		  const struct nfc_gpd_backend *backend)
{
	struct nfc_gpd_tag *tag = find_tag(session, slot->tag);

	if (!tag || tag->read != NFC_GPD_READ_FAILED ||
	    slot->retries >= NFC_GPD_READ_RETRIES)
		return false;
	slot->retries++;
	read_tag(tag, backend);
	return true;
}

static void report(const struct nfc_gpd_session *session, const char *what,
		   const char *name)
{
	if (!session->log)
		return;
	fprintf(session->log, "nfc-daemon: %s: %s\n", what, name);
	fflush(session->log);
}

bool nfc_gpd_session_update(struct nfc_gpd_session *session,
			    const struct nfc_gpd_backend *backend, double now)
{
	static struct nfc_gpd_scan scan;
	struct nfc_gpd_slot next[NFC_GPD_DEVICES_MAX];
	bool kept[NFC_GPD_DEVICES_MAX] = {false};
	bool changed = false;

	memset(&scan, 0, sizeof(scan));
	backend->scan(backend->state, &scan);
	if (scan.count > NFC_GPD_DEVICES_MAX)
		scan.count = NFC_GPD_DEVICES_MAX;
	scan.service[sizeof(scan.service) - 1] = '\0';
	if (strcmp(session->service, scan.service) != 0) {
		if (scan.service[0])
			report(session, "cannot look for readers",
			       scan.service);
		else
			report(session, "looking for readers", "ready");
		memcpy(session->service, scan.service,
		       sizeof(session->service));
		changed = true;
	}
	for (size_t i = 0; i < scan.count; i++) {
		struct nfc_gpd_seen *seen = &scan.seen[i];
		struct nfc_gpd_slot *old = NULL;

		seen->name[sizeof(seen->name) - 1] = '\0';
		for (size_t k = 0; k < session->slot_count; k++)
			if (!kept[k] && strcmp(session->slots[k].seen.name,
					       seen->name) == 0)
				old = &session->slots[k];
		memset(&next[i], 0, sizeof(next[i]));
		next[i].seen = *seen;
		if (old)
			kept[old - session->slots] = true;
		else
			report(session, "reader found", seen->name);
		if (!old || old->seen.state != seen->state)
			changed = true;
		if (same_tag(old, seen)) {
			next[i].tag = old->tag;
			next[i].retries = old->retries;
			if (retry(session, &next[i], backend))
				changed = true;
			continue;
		}
		if (old && old->tag) {
			leave(session, old->tag, now);
			changed = true;
		}
		if (seen->state == NFC_GPD_DEVICE_TAG) {
			next[i].tag = arrive(session, backend, seen, now);
			changed = true;
		}
	}
	for (size_t k = 0; k < session->slot_count; k++) {
		if (kept[k])
			continue;
		report(session, "reader gone", session->slots[k].seen.name);
		leave(session, session->slots[k].tag, now);
		changed = true;
	}
	memcpy(session->slots, next, scan.count * sizeof(next[0]));
	session->slot_count = scan.count;
	return changed;
}

size_t nfc_gpd_session_forget(struct nfc_gpd_session *session)
{
	size_t dropped = 0;

	for (size_t i = session->tag_count; i-- > 0;) {
		if (session->tags[i].left == 0)
			continue;
		drop_tag(session, i);
		dropped++;
	}
	return dropped;
}

void nfc_gpd_session_snapshot(const struct nfc_gpd_session *session, double now,
			      struct nfc_gpd_wire *out)
{
	static struct nfc_gpd_snapshot snapshot;

	memset(&snapshot, 0, sizeof(snapshot));
	snapshot.time = now;
	memcpy(snapshot.service, session->service, sizeof(snapshot.service));
	snapshot.has_devices = snapshot.has_tags = true;
	snapshot.device_count = session->slot_count;
	for (size_t i = 0; i < session->slot_count; i++) {
		struct nfc_gpd_device *device = &snapshot.devices[i];

		memcpy(device->name, session->slots[i].seen.name,
		       sizeof(device->name));
		device->state = session->slots[i].seen.state;
		device->tag = session->slots[i].tag;
	}
	/* The tags are encoded from where they are, not copied. */
	snapshot.tags = (struct nfc_gpd_tag *)session->tags;
	snapshot.tag_count = session->tag_count;
	nfc_gpd_wire_clear(out);
	nfc_gpd_snapshot_encode(out, &snapshot);
}
