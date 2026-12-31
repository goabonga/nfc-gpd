/* SPDX-License-Identifier: MIT */
/* Copyright (c) 2026 Chris <goabonga@pm.me> */

#include "fake_pcsc.h"
#include "fixture.h"
#include "pcsc.h"

#include <errno.h>

static const unsigned char atr[] = {0x3b, 0x81, 0x80, 0x01, 0x80, 0x80};
static struct nfc_gpd_backend backend;
static struct nfc_gpd_scan scan;

static void start(void)
{
	memset(&fake_pcsc, 0, sizeof(fake_pcsc));
	CHECK(nfc_gpd_pcsc_open(&backend) == 0);
}

static void stop(void)
{
	backend.free(backend.state);
	/* Nothing is left open in the service. */
	CHECK(fake_pcsc.contexts == 0 && fake_pcsc.cards == 0);
}

static struct fake_reader *add(const char *name, DWORD state)
{
	struct fake_reader *reader = &fake_pcsc.readers[fake_pcsc.count++];

	memset(reader, 0, sizeof(*reader));
	reader->name = name;
	reader->state = state;
	if (state & (DWORD)SCARD_STATE_PRESENT) {
		memcpy(reader->atr, atr, sizeof(atr));
		reader->atr_size = sizeof(atr);
	}
	return reader;
}

static void test_service(void)
{
	start();
	/* No service: the scan says so, and asks again the next time. */
	fake_pcsc.establish = SCARD_E_NO_SERVICE;
	backend.scan(backend.state, &scan);
	CHECK(strcmp(scan.service, "the PC/SC service (pcscd) does not "
				   "answer: Service not available.") == 0);
	CHECK(scan.count == 0 && fake_pcsc.contexts == 0);
	CHECK(backend.open(backend.state, "Reader") == ENOTCONN);
	fake_pcsc.establish = SCARD_S_SUCCESS;
	backend.scan(backend.state, &scan);
	CHECK(scan.service[0] == '\0' && scan.count == 0);
	CHECK(fake_pcsc.contexts == 1);
	/* The same context serves the scans that follow. */
	backend.scan(backend.state, &scan);
	CHECK(fake_pcsc.contexts == 1);
	/* The service stops: its context is dropped, then made again. */
	fake_pcsc.list = SCARD_E_SERVICE_STOPPED;
	backend.scan(backend.state, &scan);
	CHECK(scan.service[0] && fake_pcsc.contexts == 0);
	fake_pcsc.list = SCARD_S_SUCCESS;
	backend.scan(backend.state, &scan);
	CHECK(scan.service[0] == '\0' && fake_pcsc.contexts == 1);
	stop();
}

static void test_readers(void)
{
	struct fake_reader *reader;

	start();
	add("Reader A 00 00", SCARD_STATE_EMPTY | (3UL << 16U));
	add("Reader B 00 00", SCARD_STATE_PRESENT | (5UL << 16U));
	add("Reader C 00 00", SCARD_STATE_PRESENT | SCARD_STATE_MUTE);
	add("Reader D 00 00", SCARD_STATE_UNAVAILABLE);
	backend.scan(backend.state, &scan);
	CHECK(scan.service[0] == '\0' && scan.count == 4);
	CHECK(strcmp(scan.seen[0].name, "Reader A 00 00") == 0);
	CHECK(scan.seen[0].state == NFC_GPD_DEVICE_EMPTY);
	CHECK(scan.seen[0].events == 3 && scan.seen[0].atr_size == 0);
	CHECK(strcmp(scan.seen[1].name, "Reader B 00 00") == 0);
	CHECK(scan.seen[1].state == NFC_GPD_DEVICE_TAG);
	CHECK(scan.seen[1].events == 5);
	CHECK(scan.seen[1].atr_size == sizeof(atr));
	CHECK(memcmp(scan.seen[1].atr, atr, sizeof(atr)) == 0);
	/* A card that does not answer its reader is no tag to read. */
	CHECK(scan.seen[2].state == NFC_GPD_DEVICE_UNAVAILABLE);
	CHECK(scan.seen[2].atr_size == 0);
	CHECK(scan.seen[3].state == NFC_GPD_DEVICE_UNAVAILABLE);

	/* A reader unplugged between the two questions of a scan: nothing
	 * is seen this time, and the service is not blamed. */
	fake_pcsc.status = SCARD_E_UNKNOWN_READER;
	backend.scan(backend.state, &scan);
	CHECK(scan.count == 0 && scan.service[0] == '\0');
	CHECK(fake_pcsc.contexts == 1);
	fake_pcsc.status = SCARD_S_SUCCESS;

	/* More readers than are followed. */
	fake_pcsc.count = 0;
	for (int i = 0; i < FAKE_READERS; i++)
		add("Many", SCARD_STATE_EMPTY);
	backend.scan(backend.state, &scan);
	CHECK(scan.count == NFC_GPD_DEVICES_MAX);

	/* A name as long as PC/SC allows fits; the last reader goes. */
	fake_pcsc.count = 0;
	reader = add("0123456789012345678901234567890123456789012345678901234"
		     "5678901234567890123456789012345678901234567890123456789"
		     "01234567890123456",
		     SCARD_STATE_EMPTY);
	backend.scan(backend.state, &scan);
	CHECK(scan.count == 1 && strlen(scan.seen[0].name) == 127);
	CHECK(strcmp(scan.seen[0].name, reader->name) == 0);
	fake_pcsc.count = 0;
	backend.scan(backend.state, &scan);
	CHECK(scan.count == 0 && scan.service[0] == '\0');
	stop();
}

static void test_cards(void)
{
	static const uint8_t command[] = {0xff, 0xca, 0x00, 0x00, 0x00};
	uint8_t answer[NFC_GPD_ANSWER_MAX];
	struct fake_reader *reader;
	size_t size = 99;

	start();
	reader = add("Reader A 00 00", SCARD_STATE_PRESENT);
	add("Reader B 00 00", SCARD_STATE_EMPTY);
	/* Nothing is sent before a card is opened. */
	CHECK(backend.transmit(backend.state, command, sizeof(command), answer,
			       &size) == ENOTCONN);
	CHECK(size == 0);
	backend.scan(backend.state, &scan);
	/* The card is taken for the daemon alone. */
	CHECK(backend.open(backend.state, "Reader A 00 00") == 0);
	CHECK(fake_pcsc.cards == 1);
	CHECK(fake_pcsc.share == SCARD_SHARE_EXCLUSIVE);
	CHECK(strcmp(fake_pcsc.connected, "Reader A 00 00") == 0);
	CHECK(backend.transmit(backend.state, command, sizeof(command), answer,
			       &size) == 0);
	CHECK(fake_pcsc.command_size == sizeof(command));
	CHECK(memcmp(fake_pcsc.command, command, sizeof(command)) == 0);
	CHECK(fake_pcsc.pci == SCARD_PCI_T1);
	CHECK(size == sizeof(command) + 2);
	CHECK(answer[0] == 0xff && answer[size - 2] == 0x90);
	/* The card is taken away in the middle. */
	fake_pcsc.transmit = SCARD_W_REMOVED_CARD;
	CHECK(backend.transmit(backend.state, command, sizeof(command), answer,
			       &size) == EIO);
	CHECK(size == 0);
	fake_pcsc.transmit = SCARD_S_SUCCESS;
	backend.close(backend.state);
	CHECK(fake_pcsc.cards == 0);
	backend.close(backend.state);
	CHECK(fake_pcsc.cards == 0);
	CHECK(backend.transmit(backend.state, command, sizeof(command), answer,
			       &size) == ENOTCONN);

	/* A card another program uses, no card, and other failures. */
	reader->busy = true;
	CHECK(backend.open(backend.state, "Reader A 00 00") == EBUSY);
	reader->busy = false;
	CHECK(backend.open(backend.state, "Reader B 00 00") == ENODEV);
	CHECK(backend.open(backend.state, "Reader Z") == EIO);
	fake_pcsc.connect = SCARD_W_REMOVED_CARD;
	CHECK(backend.open(backend.state, "Reader A 00 00") == ENODEV);
	fake_pcsc.connect = SCARD_S_SUCCESS;
	CHECK(fake_pcsc.cards == 0);

	/* A card left open goes with the backend. */
	CHECK(backend.open(backend.state, "Reader A 00 00") == 0);
	stop();
}

int main(void)
{
	test_service();
	test_readers();
	test_cards();
	if (failures)
		return 1;
	puts("pcsc tests passed");
	return 0;
}
