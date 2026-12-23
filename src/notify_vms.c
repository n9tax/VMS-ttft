/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Copyright (C) 2026 Joe <joe@n9tax.com> */
/*
 * notify_vms.c - the game's side of the scoreboard link, on OpenVMS.
 *
 * The hub creates a mailbox and writes its device name into the rendezvous
 * file.  We read that name, $ASSIGN a channel to it, and write fixed-size
 * records with IO$M_NOW.
 *
 * Why the device name and not a logical name: a mailbox channel number is
 * private to the process that created it and means nothing to anybody else,
 * and sharing it through a group logical name would need the GRPNAM privilege
 * and force every player into one UIC group.  A device name is just a string;
 * any process told it can $ASSIGN to it.  See
 * VMS_dev_notes/INTER_APP_MESSAGING.md.
 *
 * Read notify.h before changing anything here.  Every failure path in this
 * file is deliberately silent.
 */
#include "notify.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ssdef.h>
#include <iodef.h>
#include <descrip.h>
#include <starlet.h>

#ifndef IO$M_NOW
#define IO$M_NOW 0x40
#endif

typedef struct {
    unsigned short status;
    unsigned short count;
    unsigned int   info;
} IOSB;

static unsigned short mbx_chan = 0;

/* -1 not tried, 0 gave up, 1 connected.  Tried once and then left alone: a
 * game that retried the rendezvous on every score would sit re-reading a file
 * that is not there for the whole session. */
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
    char addr[SCORE_ADDR_LEN];
    struct dsc$descriptor_s d;
    FILE *f;
    int n;

    state = 0;                       /* assume failure; every exit below is one */

    rendezvous_path(path, (int)sizeof(path));
    if (path[0] == '\0')
        return;

    /* stdio, not open()/read(): the UNIX I/O layer does not link on this RTL. */
    f = fopen(path, "r");
    if (f == NULL)
        return;                      /* no hub running -- entirely normal */
    if (fgets(addr, (int)sizeof(addr), f) == NULL) {
        fclose(f);
        return;
    }
    fclose(f);

    /* Trim the newline and any trailing blanks the file may carry. */
    n = (int)strlen(addr);
    while (n > 0 && (addr[n - 1] == '\n' || addr[n - 1] == '\r' ||
                     addr[n - 1] == ' '  || addr[n - 1] == '\t'))
        addr[--n] = '\0';
    if (n == 0)
        return;

    d.dsc$w_length  = (unsigned short)n;
    d.dsc$b_dtype   = DSC$K_DTYPE_T;
    d.dsc$b_class   = DSC$K_CLASS_S;
    d.dsc$a_pointer = addr;

    /* A stale file from a hub that crashed names a mailbox that no longer
     * exists, and this fails.  That is the expected outcome, not an error. */
    if ((sys$assign(&d, &mbx_chan, 0, 0) & 1) == 0) {
        mbx_chan = 0;
        return;
    }

    state = 1;
}

static void send_msg(const ScoreMsg *m)
{
    IOSB iosb;

    if (state < 0)
        connect_once();
    if (state != 1 || mbx_chan == 0)
        return;

    /* IO$M_NOW: if the hub has stopped reading and its mailbox is full, this
     * drops the message rather than stalling us until it drains.  Dropping is
     * correct -- the next nudge that gets through makes the hub re-read every
     * file and catch up on whatever it missed. */
    sys$qiow(0, mbx_chan, IO$_WRITEVBLK | IO$M_NOW, &iosb, 0, 0,
             (void *)m, sizeof(*m), 0, 0, 0, 0);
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
    if (mbx_chan != 0) {
        sys$dassgn(mbx_chan);
        mbx_chan = 0;
    }
    state = -1;
}
