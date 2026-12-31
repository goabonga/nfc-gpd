/* SPDX-License-Identifier: MIT */
/* Copyright (c) 2026 Chris <goabonga@pm.me> */

#include "report.h"

#include "client.h"
#include "ndef.h"
#include "tagtext.h"

#include <string.h>

/* Writes text without the bytes a terminal would obey. */
static void put(FILE *out, const char *text)
{
	for (; *text; text++) {
		unsigned char c = (unsigned char)*text;

		fputc(c < 0x20 || c == 0x7f ? '?' : c, out);
	}
}

static void print_tag(const struct nfc_gpd_tag *tag, FILE *out)
{
	char text[NFC_GPD_NDEF_TEXT_MAX + 64], clock[16];

	fprintf(out, "  %s  %-7s  ",
		nfc_gpd_clock(clock, sizeof(clock), tag->arrived),
		tag->left != 0 ? "left" : "present");
	put(out, tag->type);
	if (tag->uid_size)
		fprintf(out, "  %s",
			nfc_gpd_hex(text, sizeof(text), tag->uid, tag->uid_size,
				    ":"));
	fputs("  on ", out);
	put(out, tag->reader);
	if (tag->has_ndef) {
		fputs("  NDEF: ", out);
		put(out, nfc_gpd_tag_summary(tag, text, sizeof(text)));
	}
	fputc('\n', out);
}

void nfc_gpd_report_print(const struct nfc_gpd_snapshot *snapshot, FILE *out)
{
	if (snapshot->service[0]) {
		fputs("nfc-daemon cannot look for readers: ", out);
		put(out, snapshot->service);
		fputc('\n', out);
	}
	fprintf(out, "Readers: %zu\n", snapshot->device_count);
	for (size_t i = 0; i < snapshot->device_count; i++) {
		const struct nfc_gpd_device *device = &snapshot->devices[i];

		fputs("  ", out);
		put(out, device->name);
		fprintf(out, ": %s\n",
			nfc_gpd_device_state_name(device->state));
	}
	fprintf(out, "Tags: %zu\n", snapshot->tag_count);
	/* The latest first, as the interface shows them. */
	for (size_t i = snapshot->tag_count; i > 0; i--)
		print_tag(&snapshot->tags[i - 1], out);
}

int nfc_gpd_report(const char *path, FILE *out, FILE *err)
{
	struct nfc_gpd_snapshot snapshot;
	int error = nfc_gpd_client_fetch(path, &snapshot);

	if (error) {
		fprintf(err, "nfc: nfc-daemon does not answer on %s: %s\n",
			path, strerror(error));
		return 1;
	}
	nfc_gpd_report_print(&snapshot, out);
	nfc_gpd_snapshot_free(&snapshot);
	return 0;
}
