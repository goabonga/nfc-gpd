/* SPDX-License-Identifier: MIT */
/* Copyright (c) 2026 Chris <goabonga@pm.me> */

#include "fixture.h"
#include "wire.h"

#include <errno.h>
#include <sys/socket.h>

static void test_values(void)
{
	struct nfc_gpd_wire w;
	struct nfc_gpd_reader r;
	const uint8_t *blob;
	size_t size;
	char text[8];

	nfc_gpd_wire_init(&w);
	nfc_gpd_put_u32(&w, 0x01020304);
	nfc_gpd_put_u64(&w, 0x1122334455667788ULL);
	nfc_gpd_put_f64(&w, 2.5);
	nfc_gpd_put_f64(&w, NAN);
	nfc_gpd_put_str(&w, "hello");
	nfc_gpd_put_blob(&w, "\x01\x02", 2);
	nfc_gpd_put_blob(&w, NULL, 0);
	nfc_gpd_put_bytes(&w, "xyz", 3);
	CHECK(!w.failed);
	/* Integers are big-endian whatever the machine. */
	CHECK(w.data[0] == 1 && w.data[3] == 4 && w.data[4] == 0x11);

	nfc_gpd_reader_init(&r, w.data, w.size);
	CHECK(nfc_gpd_get_u32(&r) == 0x01020304);
	CHECK(nfc_gpd_get_u64(&r) == 0x1122334455667788ULL);
	CHECK(nfc_gpd_get_f64(&r) == 2.5);
	CHECK(isnan(nfc_gpd_get_f64(&r)));
	/* A string longer than the room given is cut, not overflowed. */
	nfc_gpd_get_str(&r, text, 4);
	CHECK(strcmp(text, "hel") == 0);
	blob = nfc_gpd_get_blob(&r, &size);
	CHECK(blob && size == 2 && blob[0] == 1 && blob[1] == 2);
	/* An empty blob has no bytes to point at. */
	CHECK(!nfc_gpd_get_blob(&r, &size) && size == 0);
	CHECK(!r.failed && r.left == 3);
	CHECK(memcmp(r.p, "xyz", 3) == 0);
	nfc_gpd_wire_free(&w);
}

static void test_underflow(void)
{
	static const uint8_t data[] = {0, 0, 0, 9, 'a'};
	struct nfc_gpd_reader r;
	size_t size;
	char text[8];

	nfc_gpd_reader_init(&r, data, sizeof(data));
	nfc_gpd_get_str(&r, text, sizeof(text));
	/* The length announces more than there is. */
	CHECK(r.failed);
	CHECK(text[0] == '\0');
	/* Once failed, everything reads as zero. */
	CHECK(nfc_gpd_get_u32(&r) == 0);

	nfc_gpd_reader_init(&r, data, 3);
	CHECK(nfc_gpd_get_u32(&r) == 0 && r.failed);

	/* A blob longer than what remains is no blob. */
	nfc_gpd_reader_init(&r, data, sizeof(data));
	CHECK(!nfc_gpd_get_blob(&r, &size) && size == 0 && r.failed);
}

static void test_sections(void)
{
	struct nfc_gpd_wire w;
	struct nfc_gpd_reader r, sub;
	uint32_t tag;
	size_t mark;

	nfc_gpd_wire_init(&w);
	mark = nfc_gpd_wire_begin(&w, 7);
	nfc_gpd_put_u32(&w, 42);
	nfc_gpd_wire_end(&w, mark);
	mark = nfc_gpd_wire_begin(&w, 8);
	nfc_gpd_wire_end(&w, mark);

	nfc_gpd_reader_init(&r, w.data, w.size);
	CHECK(nfc_gpd_get_section(&r, &tag, &sub));
	CHECK(tag == 7 && sub.left == 4 && nfc_gpd_get_u32(&sub) == 42);
	CHECK(nfc_gpd_get_section(&r, &tag, &sub));
	CHECK(tag == 8 && sub.left == 0);
	CHECK(!nfc_gpd_get_section(&r, &tag, &sub));

	/* A section longer than what remains is damaged. */
	w.data[7] = 99;
	nfc_gpd_reader_init(&r, w.data, w.size);
	CHECK(!nfc_gpd_get_section(&r, &tag, &sub) && r.failed);
	nfc_gpd_wire_free(&w);
}

static void test_header(void)
{
	uint8_t h[NFC_GPD_FRAME_HEADER];
	uint32_t length, version;
	int type;

	nfc_gpd_frame_header_pack(h, NFC_GPD_FRAME_SNAPSHOT, 1234);
	CHECK(nfc_gpd_frame_header_unpack(h, &type, &length, &version) == 0);
	CHECK(type == NFC_GPD_FRAME_SNAPSHOT && length == 1234);
	CHECK(version == NFC_GPD_PROTOCOL_VERSION);

	h[0] ^= 0xffU;
	CHECK(nfc_gpd_frame_header_unpack(h, &type, &length, &version) ==
	      EPROTO);
	h[0] ^= 0xffU;

	/* A newer protocol is reported with its version. */
	h[7] = NFC_GPD_PROTOCOL_VERSION + 1U;
	CHECK(nfc_gpd_frame_header_unpack(h, &type, &length, &version) ==
	      EPROTONOSUPPORT);
	CHECK(version == NFC_GPD_PROTOCOL_VERSION + 1);
	h[7] = NFC_GPD_PROTOCOL_VERSION;

	nfc_gpd_frame_header_pack(h, NFC_GPD_FRAME_SNAPSHOT,
				  NFC_GPD_FRAME_MAX + 1);
	CHECK(nfc_gpd_frame_header_unpack(h, &type, &length, &version) ==
	      EMSGSIZE);
}

static void test_frames(void)
{
	int fds[2];
	struct nfc_gpd_wire payload;
	uint8_t header[NFC_GPD_FRAME_HEADER];
	int type;

	CHECK(socketpair(AF_UNIX, SOCK_STREAM, 0, fds) == 0);
	CHECK(nfc_gpd_frame_send(fds[0], NFC_GPD_FRAME_SNAPSHOT, "abc", 3) ==
	      0);
	CHECK(nfc_gpd_frame_send(fds[0], NFC_GPD_FRAME_SNAPSHOT_REQUEST, NULL,
				 0) == 0);
	nfc_gpd_wire_init(&payload);
	CHECK(nfc_gpd_frame_recv(fds[1], &type, &payload) == 0);
	CHECK(type == NFC_GPD_FRAME_SNAPSHOT && payload.size == 3);
	CHECK(memcmp(payload.data, "abc", 3) == 0);
	nfc_gpd_wire_free(&payload);
	nfc_gpd_wire_init(&payload);
	CHECK(nfc_gpd_frame_recv(fds[1], &type, &payload) == 0);
	CHECK(type == NFC_GPD_FRAME_SNAPSHOT_REQUEST && payload.size == 0);
	nfc_gpd_wire_free(&payload);

	/* The peer went away in the middle of a frame: a header announcing
	 * ten bytes, three of them, then nothing. */
	nfc_gpd_frame_header_pack(header, NFC_GPD_FRAME_SNAPSHOT, 10);
	CHECK(write(fds[0], header, sizeof(header)) == sizeof(header));
	CHECK(write(fds[0], "abc", 3) == 3);
	CHECK(shutdown(fds[0], SHUT_WR) == 0);
	nfc_gpd_wire_init(&payload);
	CHECK(nfc_gpd_frame_recv(fds[1], &type, &payload) == ECONNRESET);
	nfc_gpd_wire_free(&payload);
	close(fds[0]);
	close(fds[1]);
}

int main(void)
{
	test_values();
	test_underflow();
	test_sections();
	test_header();
	test_frames();
	if (failures)
		return 1;
	puts("wire tests passed");
	return 0;
}
