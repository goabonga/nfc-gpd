/* SPDX-License-Identifier: MIT */
/* Copyright (c) 2026 Chris <goabonga@pm.me> */

#ifndef NFC_GPD_REPORT_H
#define NFC_GPD_REPORT_H

#include "snapshot.h"

#include <stdio.h>

/* Writes the readers and the tags of a snapshot as text, a line each. */
void nfc_gpd_report_print(const struct nfc_gpd_snapshot *snapshot, FILE *out);

/*
 * Asks the daemon listening on path for its snapshot and writes it on out.
 * Returns 0, or 1 with a message on err when the daemon does not answer.
 */
int nfc_gpd_report(const char *path, FILE *out, FILE *err);

#endif /* NFC_GPD_REPORT_H */
