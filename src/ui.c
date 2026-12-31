/* SPDX-License-Identifier: MIT */
/* Copyright (c) 2026 Chris <goabonga@pm.me> */

#include "client.h"
#include "config.h"
#include "help.h"
#include "nfc-gpd.h"
#include "socket.h"
#include "tagpage.h"
#include "tagview.h"

#include <ctui/statusbar.h>
#include <ctui/tabbar.h>
#include <ctui/text.h>
#include <ctui/theme.h>
#include <curses.h>
#include <errno.h>
#include <locale.h>
#include <signal.h>
#include <stdbool.h>
#include <stdio.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

#define BRAND_UNICODE "\xf3\xb0\x8e\x96" /* the NFC mark (Nerd Fonts) */
#define BRAND_ASCII "[n]"

/* How long getch() waits before the loop looks at the clock again. */
#define TICK_MS 100
/* Seconds between two snapshots asked of the daemon. */
#define REFRESH_S 0.5
#define ESC 27
/* Rows scrolled by a turn of the mouse wheel. */
#define WHEEL_ROWS 3
/* The rows a message takes above the tags, the empty one under it
 * included. */
#define MESSAGE_ROWS 3

static volatile sig_atomic_t quit;

static void on_signal(int number)
{
	(void)number;
	quit = 1;
}

static double now_seconds(void)
{
	struct timespec ts;

	clock_gettime(CLOCK_MONOTONIC, &ts);
	return (double)ts.tv_sec + (double)ts.tv_nsec / 1e9;
}

typedef struct app {
	const nfc_gpd_config *config;
	const char *socket;
	nfc_gpd_help help;
	/* The latest snapshot of the daemon; the tables read it. */
	struct nfc_gpd_snapshot snapshot;
	bool have_snapshot;
	/* 0, or the errno value of the last request the daemon did not
	 * answer; when it was sent, on the monotonic clock. */
	int error;
	double fetched;
	struct nfc_gpd_tagpage page;
	/* All of one tag, shown in place of the readers and the tags. */
	struct nfc_gpd_tagview view;
} app;

/* Asks the daemon for a snapshot; on failure the last one stays shown. */
static void fetch(app *a)
{
	struct nfc_gpd_snapshot snapshot;

	a->fetched = now_seconds();
	a->error = nfc_gpd_client_fetch(a->socket, &snapshot);
	if (a->error)
		return;
	if (a->have_snapshot)
		nfc_gpd_snapshot_free(&a->snapshot);
	a->snapshot = snapshot;
	a->have_snapshot = true;
	nfc_gpd_tagpage_update(&a->page, &a->snapshot);
	nfc_gpd_tagview_sync(&a->view, &a->snapshot);
}

/* Asks the daemon to forget the tags that left, for every program that
 * asks it, then shows what is left. */
static void forget(app *a)
{
	a->error = nfc_gpd_client_forget(a->socket);
	if (!a->error)
		fetch(a);
}

/* The brand on green and its divider into the bar. */
static void draw_brand(const char *icon)
{
	const ctui_palette *palette = ctui_theme_palette();
	char text[32];

	snprintf(text, sizeof(text), " %s ", icon);
	int x = ctui_put(0, 0, COLS, text,
			 ctui_attr_color(palette->dark, palette->green));
	ctui_put(0, x, COLS - x, ctui_theme_glyphs()->hard_right,
		 ctui_attr_color(palette->green,
				 ctui_tone_background(CTUI_TONE_BAR)));
}

/* The rows between the bars. */
static int body_rows(void)
{
	return LINES > 2 ? LINES - 2 : 0;
}

/*
 * How the body is shared: the readers, or a message when there is none,
 * then the tags. A part that is not shown has no height.
 */
struct split {
	int devices_rows, message_rows;
	int tags_y, tags_rows;
};

static struct split split_body(const app *a)
{
	struct split split = {0};
	int rows = body_rows(), top;

	if (a->snapshot.service[0] || !a->snapshot.device_count)
		split.message_rows = rows > MESSAGE_ROWS + 2 ? MESSAGE_ROWS : 0;
	else
		split.devices_rows =
		    nfc_gpd_tagpage_device_rows(&a->page, rows);
	/* An empty row keeps the readers apart from the tags. */
	top = split.devices_rows + split.message_rows;
	if (split.devices_rows)
		top++;
	split.tags_y = 1 + top;
	split.tags_rows = rows - top;
	return split;
}

/* Why the daemon is not asked anything, and what to do about it. */
static void draw_no_daemon(const app *a)
{
	char line[4200];

	snprintf(line, sizeof(line), "nfc-daemon does not answer on %s: %s.",
		 a->socket, strerror(a->error));
	ctui_put(2, 2, COLS - 4, line, ctui_attr(CTUI_PAIR_ERROR, false));
	if (body_rows() < 3)
		return;
	if (a->error == EACCES)
		ctui_put(3, 2, COLS - 4,
			 "The socket is for the members of the group nfc-gpd.",
			 ctui_attr(CTUI_PAIR_MUTED, false));
	else if (a->error == ENOENT || a->error == ECONNREFUSED)
		ctui_put(3, 2, COLS - 4,
			 "Is it running? Start it with: systemctl start "
			 "nfc-daemon.service",
			 ctui_attr(CTUI_PAIR_MUTED, false));
}

/* Why there is no reader to show. */
static void draw_no_reader(const app *a)
{
	char line[256];

	if (a->snapshot.service[0]) {
		snprintf(line, sizeof(line),
			 "nfc-daemon cannot look for readers: %s",
			 a->snapshot.service);
		ctui_put(1, 2, COLS - 4, line,
			 ctui_attr(CTUI_PAIR_ERROR, false));
		ctui_put(2, 2, COLS - 4,
			 "Is pcscd installed? Its socket is enabled with: "
			 "systemctl enable --now pcscd.socket",
			 ctui_attr(CTUI_PAIR_MUTED, false));
		return;
	}
	ctui_put(1, 2, COLS - 4,
		 "No reader. Plug one in: nfc-daemon finds it by itself.",
		 ctui_attr(CTUI_PAIR_BODY, false));
	ctui_put(2, 2, COLS - 4,
		 "A reader that stays unseen may be held by the kernel: see "
		 "nfc-daemon(8).",
		 ctui_attr(CTUI_PAIR_MUTED, false));
}

static void draw_body(app *a)
{
	struct split split = split_body(a);

	if (body_rows() < 2)
		return;
	if (!a->have_snapshot) {
		if (a->error)
			draw_no_daemon(a);
		return;
	}
	if (a->view.open) {
		nfc_gpd_tagview_draw(&a->view, 1, 0, COLS, body_rows());
		return;
	}
	if (split.message_rows)
		draw_no_reader(a);
	if (split.devices_rows)
		nfc_gpd_tagpage_draw_devices(&a->page, 1, 0, COLS,
					     split.devices_rows);
	if (!a->snapshot.tag_count)
		ctui_put(split.tags_y, 2, COLS - 4,
			 a->snapshot.device_count
			     ? "No tag yet. Put one on a reader."
			     : "No tag yet.",
			 ctui_attr(CTUI_PAIR_MUTED, false));
	else if (split.tags_rows >= 2)
		nfc_gpd_tagpage_draw_tags(&a->page, split.tags_y, 0, COLS,
					  split.tags_rows);
}

/* "1 reader", "2 readers", "no reader". */
static void count_text(char *out, size_t size, size_t count, const char *what)
{
	if (count)
		snprintf(out, size, "%zu %s%s", count, what,
			 count > 1 ? "s" : "");
	else
		snprintf(out, size, "no %s", what);
}

static void draw(app *a)
{
	bool unicode = ctui_theme_unicode();
	/* The trailing space keeps the cell of the divider. */
	ctui_tabbar bar = {.brand =
			       unicode ? BRAND_UNICODE " " : BRAND_ASCII " "};
	char state[160] = "", tags[64] = "";
	ctui_segment left[3] = {{"nfc-gpd", CTUI_TONE_DARK, true}};
	size_t count = 1;
	const ctui_segment right[] = {{NFC_GPD_VERSION, CTUI_TONE_DARK, false}};

	if (a->error && a->have_snapshot) {
		/* The tables show what the daemon last said. */
		snprintf(state, sizeof(state), "nfc-daemon: %s",
			 strerror(a->error));
		left[count++] = (ctui_segment){state, CTUI_TONE_BAD, false};
	} else if (a->have_snapshot) {
		count_text(state, sizeof(state), a->snapshot.device_count,
			   "reader");
		count_text(tags, sizeof(tags), a->snapshot.tag_count, "tag");
		if (a->view.open)
			snprintf(tags, sizeof(tags), "tag %llu%s",
				 (unsigned long long)a->view.tag.id,
				 a->view.memory ? ": memory" : "");
		left[count++] = (ctui_segment){state, CTUI_TONE_IDLE, false};
		left[count++] = (ctui_segment){tags, CTUI_TONE_INFO, false};
	}
	ctui_style_begin(&a->config->style);
	erase();
	if (LINES > 0) {
		ctui_tabbar_draw(0, &bar);
		draw_brand(unicode ? BRAND_UNICODE : BRAND_ASCII);
	}
	draw_body(a);
	if (LINES > 1)
		ctui_statusbar_draw(LINES - 1, left, count, right, 1);
	nfc_gpd_help_draw(&a->help);
	ctui_style_end();
	refresh();
}

/* Whether the tags are what the body shows. */
static bool tags_shown(const app *a)
{
	return a->have_snapshot && a->snapshot.tag_count &&
	       split_body(a).tags_rows >= 2;
}

/* A left press or a turn of the wheel on the body. */
static void body_mouse(app *a, const MEVENT *event)
{
	struct split split = split_body(a);
	int wheel = event->bstate & BUTTON4_PRESSED   ? -1
		    : event->bstate & BUTTON5_PRESSED ? 1
						      : 0;

	if (a->view.open) {
		if (wheel)
			nfc_gpd_tagview_wheel(&a->view, COLS, body_rows(),
					      wheel * WHEEL_ROWS);
		else if ((event->bstate &
			  (BUTTON1_PRESSED | BUTTON1_CLICKED)) &&
			 event->y >= 1 && event->y < 1 + body_rows())
			nfc_gpd_tagview_press(&a->view, COLS, event->y - 1,
					      event->x);
		return;
	}
	if (!tags_shown(a))
		return;
	if (wheel)
		nfc_gpd_tagpage_wheel(&a->page, split.tags_rows,
				      wheel * WHEEL_ROWS);
	else if ((event->bstate & (BUTTON1_PRESSED | BUTTON1_CLICKED)) &&
		 event->y >= split.tags_y &&
		 event->y < split.tags_y + split.tags_rows)
		nfc_gpd_tagpage_press(&a->page, COLS, split.tags_rows,
				      event->y - split.tags_y, event->x);
}

static void mouse(app *a)
{
	MEVENT event;

	/* One KEY_MOUSE can stand for several queued events. */
	while (getmouse(&event) == OK) {
		if (a->help.open)
			nfc_gpd_help_mouse(&a->help, event.y, event.x,
					   event.bstate, LINES, COLS);
		else
			body_mouse(a, &event);
	}
}

static void key(app *a, int key)
{
	nfc_gpd_action action = nfc_gpd_config_action(a->config, key);

	if (a->help.open)
		nfc_gpd_help_key(&a->help, key, LINES, COLS);
	else if (action == NFC_GPD_ACT_HELP)
		nfc_gpd_help_open(&a->help);
	else if (action == NFC_GPD_ACT_QUIT)
		quit = 1;
	else if (a->view.open && (action == NFC_GPD_ACT_DETAIL || key == ESC))
		nfc_gpd_tagview_close(&a->view);
	else if (action == NFC_GPD_ACT_DETAIL && tags_shown(a))
		nfc_gpd_tagview_open(&a->view,
				     nfc_gpd_tagpage_selected(&a->page));
	else if (action == NFC_GPD_ACT_FORGET)
		forget(a);
	else if (action == NFC_GPD_ACT_MEMORY &&
		 (a->view.open ||
		  (tags_shown(a) &&
		   nfc_gpd_tagview_open(&a->view,
					nfc_gpd_tagpage_selected(&a->page)))))
		nfc_gpd_tagview_toggle_memory(&a->view);
	else if (action == NFC_GPD_ACT_COUNT && a->view.open)
		nfc_gpd_tagview_key(&a->view, key, COLS, body_rows());
	else if (action == NFC_GPD_ACT_COUNT && tags_shown(a))
		nfc_gpd_tagpage_key(&a->page, key, split_body(a).tags_rows);
}

static void loop(app *a)
{
	timeout(TICK_MS);
	fetch(a);
	while (!quit) {
		if (now_seconds() - a->fetched >= REFRESH_S)
			fetch(a);
		draw(a);
		int pressed = getch();
		if (pressed == KEY_RESIZE)
			clearok(stdscr, true);
		else if (pressed == KEY_MOUSE)
			mouse(a);
		else if (pressed != ERR)
			key(a, pressed);
	}
}

int nfc_gpd_run(void)
{
	static nfc_gpd_config config;
	static app a;
	char error[512];

	if (!isatty(STDIN_FILENO) || !isatty(STDOUT_FILENO)) {
		fputs("nfc: an interactive terminal is required\n", stderr);
		return 1;
	}
	if (!nfc_gpd_config_load(&config, error, sizeof(error))) {
		fprintf(stderr, "nfc: %s\n", error);
		return 1;
	}
	setlocale(LC_ALL, "");
	signal(SIGINT, on_signal);
	signal(SIGTERM, on_signal);
	signal(SIGHUP, on_signal);
	SCREEN *screen = newterm(NULL, stdout, stdin);
	if (!screen) {
		fputs("nfc: cannot initialise the terminal\n", stderr);
		return 1;
	}
	bool ready =
	    raw() != ERR && noecho() != ERR && keypad(stdscr, true) != ERR;
	if (ready) {
		curs_set(0);
		set_escdelay(25);
		mouseinterval(0);
		mousemask(ALL_MOUSE_EVENTS, NULL);
		nfc_gpd_config_apply(&config);
		nfc_gpd_help_bind(&config);
		a.config = &config;
		a.socket = nfc_gpd_socket_default();
		nfc_gpd_tagpage_init(&a.page);
		loop(&a);
		nfc_gpd_tagview_close(&a.view);
		if (a.have_snapshot)
			nfc_gpd_snapshot_free(&a.snapshot);
		nfc_gpd_help_bind(NULL);
	}
	endwin();
	delscreen(screen);
	if (!ready)
		fputs("nfc: cannot configure the terminal\n", stderr);
	return ready ? 0 : 1;
}
