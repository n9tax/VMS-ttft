/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Copyright (C) 2026 Joe <joe@n9tax.com> */
/*
 * notify_posix.c - the game's side of the scoreboard link, for development.
 *
 * A UDP datagram to localhost stands in for the VMS mailbox.  That is not an
 * arbitrary choice: a datagram socket has the properties that matter about a
 * mailbox and that the design leans on -- whole records in, whole records out,
 * a non-blocking send, and silent loss when nobody is listening or the
 * receiver has fallen behind.  Code that is correct against this is correct
 * against the real thing, so the hub's message handling can be exercised here
 * rather than only on a VAX.
 *
 * The rendezvous file holds a port number where the VMS one holds a mailbox
 * device name.  Same file, same place, same "missing means no hub" rule.
 *
 * This file is compiled only on POSIX; the VMS build uses notify_vms.c.
 * Read notify.h before changing anything: every failure here is silent.
 */
#include "notify.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <fcntl.h>
#include <unistd.h>
#include <netinet/in.h>
#include <arpa/inet.h>
#include <sys/socket.h>

static int sock = -1;
static struct sockaddr_in hub_addr;

/* -1 not tried, 0 gave up, 1 connected.  Tried once per process, as on VMS. */
static int state = -1;

/* The hub publishes its address here.  One accessor, in the platform layer,
 * so the writer and the readers cannot disagree about the path. */
static void rendezvous_path(char *buf, int size)
{
    const char *p = score_rdv_path();
    int n = (int)strlen(p);

    buf[0] = '\0';
    if (n <= 0 || n >= size) return;
    strcpy(buf, p);
}

static void connect_once(void)
{
    char path[256];
    char line[64];
    FILE *f;
    int port = 0;

    state = 0;                       /* assume failure */

    rendezvous_path(path, (int)sizeof(path));
    if (path[0] == '\0')
        return;

    f = fopen(path, "r");
    if (f == NULL)
        return;                      /* no hub running -- normal */
    if (fgets(line, (int)sizeof(line), f) == NULL) {
        fclose(f);
        return;
    }
    fclose(f);

    port = atoi(line);
    if (port <= 0 || port > 65535)
        return;

    sock = socket(AF_INET, SOCK_DGRAM, 0);
    if (sock < 0)
        return;

    /* Non-blocking, so a full socket buffer drops the datagram instead of
     * stalling the game.  This is the IO$M_NOW of the VMS side. */
    fcntl(sock, F_SETFL, O_NONBLOCK);

    memset(&hub_addr, 0, sizeof(hub_addr));
    hub_addr.sin_family = AF_INET;
    hub_addr.sin_port = htons((unsigned short)port);
    hub_addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);

    state = 1;
}

static void send_msg(const ScoreMsg *m)
{
    if (state < 0)
        connect_once();
    if (state != 1 || sock < 0)
        return;

    /* Return value deliberately ignored: see notify.h. */
    (void)sendto(sock, m, sizeof(*m), 0,
                 (struct sockaddr *)&hub_addr, sizeof(hub_addr));
}

static void fill(ScoreMsg *m, int kind)
{
    memset(m, 0, sizeof(*m));
    m->version = SCORE_PROTO_VERSION;
    m->kind = kind;
}

static void copy_in(char *dst, int size, const char *src)
{
    int i = 0;

    if (src != NULL)
        for (; i < size - 1 && src[i] != '\0'; i++)
            dst[i] = src[i];
    dst[i] = '\0';
}

void notify_placed(const char *game, long score, const char *name,
                   const char *detail, int place)
{
    ScoreMsg m;

    fill(&m, SCORE_MSG_PLACED);
    m.score = score;
    m.place = place;
    copy_in(m.game,   SCORE_GAME_LEN,   game);
    copy_in(m.name,   SCORE_NAME_LEN,   name);
    copy_in(m.detail, SCORE_DETAIL_LEN, detail);
    send_msg(&m);
}

void notify_rescan(void)
{
    ScoreMsg m;

    fill(&m, SCORE_MSG_RESCAN);
    send_msg(&m);
}

int notify_connected(void)
{
    if (state < 0)
        connect_once();
    return state == 1;
}

void notify_shutdown(void)
{
    if (sock >= 0) {
        close(sock);
        sock = -1;
    }
    state = -1;
}
