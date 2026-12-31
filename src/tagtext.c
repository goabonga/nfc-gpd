/* SPDX-License-Identifier: MIT */
/* Copyright (c) 2026 Chris <goabonga@pm.me> */

#include "tagtext.h"

#include "ndef.h"

#include <stdio.h>
#include <time.h>

const char *nfc_gpd_device_state_name(uint32_t state)
{
	switch (state) {
	case NFC_GPD_DEVICE_EMPTY:
		return "empty";
	case NFC_GPD_DEVICE_TAG:
		return "tag present";
	default:
		return "unavailable";
	}
}

char *nfc_gpd_clock(char *out, size_t size, double seconds)
{
	time_t when = (time_t)seconds;
	struct tm parts;

	if (!localtime_r(&when, &parts) ||
	    !strftime(out, size, "%H:%M:%S", &parts))
		snprintf(out, size, "?");
	return out;
}

char *nfc_gpd_tag_summary(const struct nfc_gpd_tag *tag, char *out, size_t size)
{
	static struct nfc_gpd_ndef ndef;
	const struct nfc_gpd_ndef_record *first = &ndef.records[0];
	char name[200], more[32] = "";
	bool whole;

	if (size)
		out[0] = '\0';
	if (!tag->has_ndef)
		return out;
	if (!tag->ndef_size) {
		snprintf(out, size, "empty message");
		return out;
	}
	whole = nfc_gpd_ndef_parse(tag->ndef, tag->ndef_size, &ndef);
	if (!ndef.count) {
		snprintf(out, size, "damaged message");
		return out;
	}
	if (ndef.count > 1 || ndef.more || !whole)
		snprintf(more, sizeof(more), " (+%zu%s)", ndef.count - 1,
			 ndef.more || !whole ? "..." : "");
	if (first->kind == NFC_GPD_NDEF_OTHER) {
		nfc_gpd_ndef_describe(first, name, sizeof(name));
		snprintf(out, size, "%s%s", name, more);
	} else {
		snprintf(out, size, "%s%s", first->text, more);
	}
	return out;
}
