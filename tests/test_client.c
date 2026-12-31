/* SPDX-License-Identifier: MIT */
/* Copyright (c) 2026 Chris <goabonga@pm.me> */

#include "client.h"
#include "daemon.h"
#include "fixture.h"
#include "server.h"

#include <errno.h>
#include <sys/wait.h>

/* What the client process does. */
enum request { FETCH, FORGET };

/*
 * Runs the client in a process of its own while this one serves it once
 * with the daemon. Returns the exit status of the client: 0 when it was
 * answered as it expects, else the errno value it got.
 */
static int serve_one(struct nfc_gpd_server *server,
		     struct nfc_gpd_daemon *daemon, enum request request)
{
	pid_t child = fork();
	int status;

	if (child == 0) {
		struct nfc_gpd_snapshot got;
		int error;

		if (request == FORGET)
			_exit(nfc_gpd_client_forget(server->path));
		error = nfc_gpd_client_fetch(server->path, &got);
		if (error)
			_exit(error);
		_exit(got.time == 1234.5 && got.has_tags &&
			      got.tag_count == 1 && got.tags[0].id == 7 &&
			      strcmp(got.service, "down") == 0
			  ? 0
			  : 255);
	}
	CHECK(nfc_gpd_server_serve(server, 5000, nfc_gpd_daemon_handle,
				   daemon) == 1);
	if (waitpid(child, &status, 0) != child || !WIFEXITED(status))
		return -1;
	return WEXITSTATUS(status);
}

static void test_requests(void)
{
	struct nfc_gpd_tag tag = {.id = 7};
	struct nfc_gpd_snapshot snapshot = {
	    .time = 1234.5, .has_tags = true, .tags = &tag, .tag_count = 1};
	struct nfc_gpd_server server;
	struct nfc_gpd_daemon daemon;
	char path[4096];

	snprintf(snapshot.service, sizeof(snapshot.service), "down");
	snprintf(path, sizeof(path), "%s/nfc-daemon.sock", fixture_root);
	CHECK(nfc_gpd_server_open(&server, path, 0600) == 0);
	nfc_gpd_daemon_init(&daemon);
	nfc_gpd_snapshot_encode(&daemon.snapshot, &snapshot);
	CHECK(serve_one(&server, &daemon, FETCH) == 0);
	CHECK(!daemon.forget);
	CHECK(serve_one(&server, &daemon, FORGET) == 0);
	CHECK(daemon.forget);

	/* An answer that is no snapshot is refused. */
	nfc_gpd_wire_clear(&daemon.snapshot);
	nfc_gpd_put_u32(&daemon.snapshot, NFC_GPD_SECTION_TAGS);
	nfc_gpd_put_u32(&daemon.snapshot, 400);
	CHECK(serve_one(&server, &daemon, FETCH) == EPROTO);
	nfc_gpd_daemon_free(&daemon);
	nfc_gpd_server_close(&server);
}

/* A daemon that answers every request with a frame of that type. */
static int answer_with(void *context, int type, struct nfc_gpd_reader *request,
		       struct nfc_gpd_wire *answer)
{
	(void)type;
	(void)request;
	(void)answer;
	return *(int *)context;
}

static void test_unexpected_answers(void)
{
	struct nfc_gpd_server server;
	char path[4096];
	int type = NFC_GPD_FRAME_FORGOTTEN, status;
	pid_t child;

	snprintf(path, sizeof(path), "%s/odd.sock", fixture_root);
	CHECK(nfc_gpd_server_open(&server, path, 0600) == 0);
	/* The answer to another question. */
	child = fork();
	if (child == 0) {
		struct nfc_gpd_snapshot got;

		_exit(nfc_gpd_client_fetch(path, &got));
	}
	CHECK(nfc_gpd_server_serve(&server, 5000, answer_with, &type) == 1);
	CHECK(waitpid(child, &status, 0) == child);
	CHECK(WIFEXITED(status) && WEXITSTATUS(status) == EPROTO);
	/* No answer at all. */
	type = 0;
	child = fork();
	if (child == 0)
		_exit(nfc_gpd_client_forget(path));
	CHECK(nfc_gpd_server_serve(&server, 5000, answer_with, &type) == 1);
	CHECK(waitpid(child, &status, 0) == child);
	CHECK(WIFEXITED(status) && WEXITSTATUS(status) == ECONNRESET);
	nfc_gpd_server_close(&server);
}

static void test_no_daemon(void)
{
	struct nfc_gpd_snapshot snapshot;
	char path[4096], too_long[300];

	snprintf(path, sizeof(path), "%s/none.sock", fixture_root);
	CHECK(nfc_gpd_client_fetch(path, &snapshot) == ENOENT);
	CHECK(nfc_gpd_client_forget(path) == ENOENT);
	/* A file that is no socket. */
	fixture_put("regular", "x");
	snprintf(path, sizeof(path), "%s/regular", fixture_root);
	CHECK(nfc_gpd_client_fetch(path, &snapshot) == ECONNREFUSED);
	memset(too_long, 'a', sizeof(too_long) - 1);
	too_long[sizeof(too_long) - 1] = '\0';
	CHECK(nfc_gpd_client_fetch(too_long, &snapshot) == ENAMETOOLONG);
	CHECK(nfc_gpd_client_forget(too_long) == ENAMETOOLONG);
}

int main(void)
{
	fixture_init();
	test_requests();
	test_unexpected_answers();
	test_no_daemon();
	fixture_free();
	if (failures)
		return 1;
	puts("client tests passed");
	return 0;
}
