/*
 * Copyright © 2026 N9TAX
 * SPDX-License-Identifier: GPL-3.0-only
 */

/**
 * \file
 * Implementation of message passing for two-player Tetris on VMS.
 *
 * VMS has no System V message queues. The natural equivalent is a mailbox: it
 * is record oriented, so message boundaries survive the way msgsnd/msgrcv
 * preserve them, and IO$M_NOW gives the non-blocking read that IPC_NOWAIT
 * gives on UNIX.
 *
 * One thing does not carry over. A System V queue identifier is meaningful
 * across the whole system, so the UNIX code can simply put its qid in a
 * message and let the other player use it. A VMS channel number is private to
 * the process that assigned it and means nothing anywhere else. The wire
 * format here therefore carries the sender's mailbox *device name* (MBAnnn:),
 * which the receiver passes to $ASSIGN to get a channel of its own.
 *
 * Finding each other follows the same shape as UNIX, where the code races to
 * create a System V queue keyed by ftok() on a file in /tmp. Here a file holds
 * the server's mailbox name and the loser of the race reads it back out. The
 * arbitration differs though, because this file cannot use O_EXCL; see
 * claim_rendezvous().
 */

#ifdef VMS

#include <descrip.h>
#include <iodef.h>
#include <ssdef.h>
#include <dvidef.h>
#include <starlet.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "two_player.h"
#include "term_io.h"

/* The rendezvous file is handled with stdio rather than open()/read()/write().
 *
 * On this VAX those three do not link. The C run-time is plainly there --
 * fprintf, getenv, remove, and the string functions all resolve -- but the
 * UNIX I/O layer is not reachable under the names DEC C emits for it, with or
 * without <unixio.h>. Rather than keep guessing at headers, this file now
 * sticks to things already proven to link: stdio, the string functions, and
 * system services.
 *
 * The cost is losing O_EXCL, which is what used to arbitrate between the two
 * players. claim_rendezvous() makes up for it by re-reading the file after
 * writing it; see the comment there.
 */

/* Long enough for the worst case a temporary mailbox produces, which is a
 * leading underscore, a node name, a dollar sign, MBA, up to five digits of
 * unit number, and a colon.
 */
#define MBX_NAME_LEN 32

/* Number of messages a mailbox can hold before writes start failing. The game
 * sends at most a couple per second. */
#define MBX_DEPTH 16

/* How long connect_to_other_game() will wait for the other player, in 1/60s
 * ticks. The UNIX implementation blocks in msgrcv() and can wait forever; a
 * bounded wait lets the caller put the player back on the title screen.
 */
#define CONNECT_TIMEOUT_TICKS (60 * 60)

/* The wire format. Only SET_RNG_SEED needs the mailbox name, but a fixed
 * layout keeps the mailbox's maximum message size constant.
 */
struct wire_message {
    uint32_t msg_type;
    uint32_t msg_data[4];
    char mbx[MBX_NAME_LEN];
};

struct iosb {
    unsigned short status;
    unsigned short count;
    unsigned int info;
};

struct item_list_3 {
    unsigned short buflen;
    unsigned short code;
    void *bufaddr;
    unsigned int *retlenaddr;
};

static unsigned short my_chan = 0;
static unsigned short other_chan = 0;
static char my_mbx[MBX_NAME_LEN];
static bool i_am_server = false;

/* Defined below, but fully_disconnect() needs it. */
static void delete_rendezvous(void);

static const char *
rendezvous_file(void)
{
    /* DEC C's getenv() resolves logical names, so TTFT$RENDEZVOUS can point
     * the two players at a directory they can both write. The default only
     * works when both players share an account, which covers the common case
     * of two terminals on one machine.
     */
    const char *f = getenv("TTFT$RENDEZVOUS");

    return (f != NULL && *f != '\0') ? f : "SYS$LOGIN:TTFT.RDV";
}

/* Ask the device the channel is assigned to for its own name. */
static int
get_mailbox_name(unsigned short chan, char *name)
{
    struct item_list_3 itmlst[2];
    unsigned int retlen = 0;
    struct iosb iosb;
    int status;

    itmlst[0].buflen = MBX_NAME_LEN - 1;
    itmlst[0].code = DVI$_DEVNAM;
    itmlst[0].bufaddr = name;
    itmlst[0].retlenaddr = &retlen;

    itmlst[1].buflen = 0;
    itmlst[1].code = 0;
    itmlst[1].bufaddr = 0;
    itmlst[1].retlenaddr = 0;

    status = sys$getdviw(0, chan, 0, itmlst, &iosb, 0, 0, 0);
    if ((status & 1) == 0)
	return -1;

    if ((iosb.status & 1) == 0)
	return -1;

    if (retlen >= MBX_NAME_LEN)
	retlen = MBX_NAME_LEN - 1;

    name[retlen] = '\0';
    return 0;
}

static int
create_my_mailbox(void)
{
    int status;

    /* A protection mask of zero denies nothing, so the other player's process
     * can get at the mailbox even under a different account.
     */
#ifdef TTFT_NO_CREMBX_FLAGS
    status = sys$crembx(0, &my_chan, sizeof(struct wire_message),
			sizeof(struct wire_message) * MBX_DEPTH, 0, 0, 0);
#else
    status = sys$crembx(0, &my_chan, sizeof(struct wire_message),
			sizeof(struct wire_message) * MBX_DEPTH, 0, 0, 0, 0);
#endif

    if ((status & 1) == 0) {
	my_chan = 0;
	return -1;
    }

    return get_mailbox_name(my_chan, my_mbx);
}

static int
assign_other_mailbox(const char *name)
{
    struct dsc$descriptor_s dsc;

    dsc.dsc$w_length = (unsigned short) strlen(name);
    dsc.dsc$b_dtype = DSC$K_DTYPE_T;
    dsc.dsc$b_class = DSC$K_CLASS_S;
    dsc.dsc$a_pointer = (char *) name;

    if ((sys$assign(&dsc, &other_chan, 0, 0) & 1) == 0) {
	other_chan = 0;
	return -1;
    }

    return 0;
}

static int
send_wire(uint32_t type, uint32_t d0, uint32_t d1, uint32_t d2, uint32_t d3)
{
    struct wire_message wm;
    struct iosb iosb;
    int status;

    if (other_chan == 0)
	return -1;

    memset(&wm, 0, sizeof(wm));
    wm.msg_type = type;
    wm.msg_data[0] = d0;
    wm.msg_data[1] = d1;
    wm.msg_data[2] = d2;
    wm.msg_data[3] = d3;
    strcpy(wm.mbx, my_mbx);

    /* IO$M_NOW matters here. Without it a write to a mailbox whose buffer
     * quota is exhausted waits for the other player to drain it, which would
     * stall the game loop. Dropping a message is the better failure: the
     * score messages double as a heartbeat and another follows in a second.
     */
    status = sys$qiow(0, other_chan, IO$_WRITEVBLK | IO$M_NOW, &iosb, 0, 0,
		      &wm, sizeof(wm), 0, 0, 0, 0);

    if ((status & 1) == 0)
	return -1;

    return (iosb.status & 1) != 0 ? 0 : -1;
}

/* Read one message if any is waiting. Returns 1 on success, -1 when the
 * mailbox is empty.
 */
static int
recv_wire(struct wire_message *wm)
{
    struct iosb iosb;
    int status;

    if (my_chan == 0)
	return -1;

    status = sys$qiow(0, my_chan, IO$_READVBLK | IO$M_NOW, &iosb, 0, 0,
		      wm, sizeof(*wm), 0, 0, 0, 0);

    if ((status & 1) == 0)
	return -1;

    /* An empty mailbox reports SS$_ENDOFFILE rather than a zero length
     * transfer, so the status has to be checked and not just the count.
     */
    if ((iosb.status & 1) == 0)
	return -1;

    if (iosb.count == 0)
	return -1;

    return 1;
}

/* Poll for a message of a particular type, giving up after a while. */
static int
await_wire(struct wire_message *wm, uint32_t want, uint16_t timeout_ticks)
{
    uint16_t i;

    for (i = 0; i < timeout_ticks; i++) {
	if (recv_wire(wm) > 0 && wm->msg_type == want)
	    return 0;

	term_sleep(1);
    }

    return -1;
}

void
fully_disconnect(void)
{
    if (other_chan != 0) {
	sys$dassgn(other_chan);
	other_chan = 0;
    }

    if (my_chan != 0) {
	sys$dassgn(my_chan);
	my_chan = 0;
    }

    /* The server owns the rendezvous file. It is normally gone by now, but
     * clean up if the connection failed part way through.
     */
    if (i_am_server) {
	delete_rendezvous();
	i_am_server = false;
    }
}

int
poll_message(struct tetris_message *tm)
{
    struct wire_message wm;

    /* main.c polls every tick whether or not this is a two-player game.
     * Bailing out here keeps single player from issuing a QIO 60 times a
     * second for nothing.
     */
    if (my_chan == 0 || other_chan == 0)
	return -1;

    if (recv_wire(&wm) <= 0)
	return -1;

    tm->msg_type = (long) wm.msg_type;
    tm->qid = 0;
    tm->msg_data[0] = wm.msg_data[0];
    tm->msg_data[1] = wm.msg_data[1];
    tm->msg_data[2] = wm.msg_data[2];
    tm->msg_data[3] = wm.msg_data[3];

    return 1;
}

int
send_ready(void)
{
    return send_wire(READY_TO_PLAY, 0, 0, 0, 0);
}

int
send_game_over(uint32_t score)
{
    return send_wire(MY_GAME_OVER, score, 0, 0, 0);
}

int
send_score(uint32_t score, uint16_t garbage_lines, uint16_t lines,
	   uint16_t level)
{
    return send_wire(SEND_SCORE, score, garbage_lines, lines, level);
}

/* Remove the rendezvous file, including any older versions VMS may have kept.
 * remove() only takes the highest one.
 */
static void
delete_rendezvous(void)
{
    const char *path = rendezvous_file();
    uint16_t i;

    for (i = 0; i < 32; i++) {
	if (remove(path) != 0)
	    return;
    }
}

/* Read whatever mailbox name the file currently holds. Returns 0 and stores
 * the name on success, -1 if the file is absent or empty.
 */
static int
read_rendezvous(char *name)
{
    FILE *f = fopen(rendezvous_file(), "r");
    char *p;
    uint16_t len;

    if (f == NULL)
	return -1;

    p = fgets(name, MBX_NAME_LEN, f);
    fclose(f);

    if (p == NULL)
	return -1;

    len = (uint16_t) strlen(name);

    while (len > 0 && (name[len - 1] == '\n' || name[len - 1] == '\r' ||
		       name[len - 1] == ' '))
	name[--len] = '\0';

    return len > 0 ? 0 : -1;
}

/* Put this process's mailbox name in the file. */
static int
write_rendezvous(void)
{
    FILE *f = fopen(rendezvous_file(), "w");

    if (f == NULL)
	return -1;

    fputs(my_mbx, f);
    fputc('\n', f);

    return fclose(f) == 0 ? 0 : -1;
}

/* Work out which player this process is.
 *
 * Returns 1 for the server (the one that waits to be contacted), 0 for the
 * client, or -1 if no arrangement could be reached.
 *
 * The UNIX version settles this with a single O_EXCL create: whoever makes the
 * file is the server. Without O_EXCL the same trick is not available, and VMS
 * file versioning makes it worse -- two processes both creating the file would
 * both succeed, one at ;1 and one at ;2.
 *
 * So the file is treated as a claim to be checked rather than a lock to be
 * taken. Write your own mailbox name, wait a moment, then read it back. If it
 * still names you, nobody else was starting at the same instant and you are
 * the server. If it names someone else, they won the race, and connecting to
 * them makes you the client. Because a reader always opens the highest version,
 * both processes agree on who that was.
 */
static int
claim_rendezvous(void)
{
    char other[MBX_NAME_LEN];
    uint16_t attempt;

    for (attempt = 0; attempt < 4; attempt++) {
	if (read_rendezvous(other) == 0) {
	    if (strcmp(other, my_mbx) == 0)
		return 1;

	    if (assign_other_mailbox(other) == 0)
		return 0;

	    /* The name is stale: a previous game left the file behind and the
	     * mailbox it names is long gone. Clear it and stake our own claim.
	     */
	    delete_rendezvous();
	}

	if (write_rendezvous() < 0)
	    return -1;

	/* Long enough for a simultaneous starter's write to land before the
	 * claim is checked. A tenth of a second is imperceptible here and the
	 * players are seconds apart in practice.
	 */
	term_sleep(6);
    }

    return -1;
}

int
connect_to_other_game(uint16_t *seed)
{
    struct wire_message wm;
    int claim;

    if (create_my_mailbox() < 0)
	return -1;

    claim = claim_rendezvous();
    if (claim < 0)
	return -1;

    if (claim == 1) {
	i_am_server = true;

	/* Wait for the client to announce itself and hand over its seed. */
	if (await_wire(&wm, SET_RNG_SEED, CONNECT_TIMEOUT_TICKS) < 0) {
	    delete_rendezvous();
	    return -1;
	}

	if (assign_other_mailbox(wm.mbx) < 0) {
	    delete_rendezvous();
	    return -1;
	}

	/* Both games run the same piece sequence, so the client's seed wins.
	 * This matches the UNIX implementation. */
	*seed = (uint16_t) wm.msg_data[0];

	if (send_wire(ACK_RNG_SEED, 0, 0, 0, 0) < 0) {
	    delete_rendezvous();
	    return -1;
	}

	/* The file has done its job; a later game starts a fresh one. */
	delete_rendezvous();
	i_am_server = false;
    } else {
	/* claim_rendezvous() already assigned a channel to the other player's
	 * mailbox on its way to deciding we are the client.
	 */
	if (send_wire(SET_RNG_SEED, *seed, 0, 0, 0) < 0)
	    return -1;

	if (await_wire(&wm, ACK_RNG_SEED, CONNECT_TIMEOUT_TICKS) < 0)
	    return -1;
    }

    return 0;
}

#endif /* VMS */
