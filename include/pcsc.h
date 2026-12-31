/* SPDX-License-Identifier: MIT */
/* Copyright (c) 2026 Chris <goabonga@pm.me> */

#ifndef NFC_GPD_PCSC_H
#define NFC_GPD_PCSC_H

#include "backend.h"

/*
 * Makes backend the readers of the PC/SC service (pcscd). The service need
 * not run yet: it is looked for at each scan. Returns 0, or ENOMEM.
 * Release it with backend->free(backend->state).
 */
int nfc_gpd_pcsc_open(struct nfc_gpd_backend *backend);

#endif /* NFC_GPD_PCSC_H */
