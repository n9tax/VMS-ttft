/*
 * Copyright © 2026 N9TAX
 * SPDX-License-Identifier: GPL-3.0-only
 */

/**
 * \file
 * Two-player message passing on RT-11: not connected yet.
 *
 * Every entry point of two_player.h is here so main.c builds unchanged and
 * the menu still offers 2 Player. Choosing it shows "Connecting to other
 * player... failed." and returns to the title screen, which is the path
 * main.c already has for a peer that never turns up.
 *
 * What a real implementation needs is only what two_player.h describes:
 * ordered, message-preserving, non-blocking delivery of struct
 * tetris_message between two copies of the game, at a couple of messages a
 * second. Candidates on RT-11, roughly in order of how little they need:
 *
 *  - A serial line between two PDP-11s. A second DLV11 port (or a DLV11-J,
 *    which has four) with the XL handler, or a hand-rolled polled driver on
 *    the port's CSRs. Each message goes as a framed packet; poll_message()
 *    reads whatever has arrived without blocking. Needs no networking at all
 *    and works between two machines in the same room.
 *  - DECnet-RT, once it is on the machine: a logical link per game.
 *  - One machine, two terminals: a multi-terminal FB monitor with one game as
 *    the background job and one as the foreground job, each on its own
 *    terminal, talking with .SDAT/.RCVD. The FB monitor's own message queue
 *    is exactly a mailbox.
 *
 * The VMS backend (two_player_vms.c) is the model to follow: it is the one
 * that already had to replace a system-wide queue id with something local,
 * and its rendezvous and timeout handling carry over as they are. Whatever
 * the transport, the peer must be running the same build -- the wire format
 * has no version field.
 */

#include "two_player.h"

int
connect_to_other_game(uint16_t *seed)
{
    (void) seed;
    return -1;
}

void
fully_disconnect(void)
{
}

int
send_ready(void)
{
    return -1;
}

int
send_game_over(uint32_t score)
{
    (void) score;
    return -1;
}

int
send_score(uint32_t score, uint16_t garbage_lines, uint16_t lines,
	   uint16_t level)
{
    (void) score;
    (void) garbage_lines;
    (void) lines;
    (void) level;
    return -1;
}

int
poll_message(struct tetris_message *tm)
{
    (void) tm;
    return 0;
}
