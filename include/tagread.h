/* SPDX-License-Identifier: MIT */
/* Copyright (c) 2026 Chris <goabonga@pm.me> */

#ifndef NFC_GPD_TAGREAD_H
#define NFC_GPD_TAGREAD_H

#include "tag.h"

#include <stddef.h>
#include <stdint.h>

/* The most bytes of an answer: 256 of data and the two status bytes. */
#define NFC_GPD_ANSWER_MAX 258

/*
 * Sends a command to the tag on a reader and receives its answer, status
 * bytes included: answer has room for NFC_GPD_ANSWER_MAX bytes and size
 * receives how many came. Returns 0, or an errno value when the tag or the
 * reader is gone.
 */
typedef int (*nfc_gpd_transmit)(void *context, const uint8_t *command,
				size_t length, uint8_t *answer, size_t *size);

/*
 * Reads what an identified tag gives to anyone: its UID, then, for a Type
 * 2 tag, its memory and the NDEF message in it, and for an ISO 14443-4 card
 * the NDEF application of a Type 4 tag when it has one. No key is ever
 * presented and nothing is written. Fills in uid, read, access, capacity,
 * memory and ndef; a card with contacts is not sent anything.
 */
void nfc_gpd_tag_read(struct nfc_gpd_tag *tag, nfc_gpd_transmit transmit,
		      void *context);

/*
 * Looks for the NDEF message in the data area of a Type 2 tag, which is a
 * list of blocks each with a type and a length. Returns false when there is
 * none or when it is cut short; an empty message is found with size zero.
 */
bool nfc_gpd_type2_ndef(const uint8_t *area, size_t area_size,
			const uint8_t **message, size_t *size);

#endif /* NFC_GPD_TAGREAD_H */
