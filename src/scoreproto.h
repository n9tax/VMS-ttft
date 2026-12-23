/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Copyright (C) 2026 Joe <joe@n9tax.com> */
/*
 * scoreproto.h - the contract between the games and the scoreboard hub.
 *
 * This file is COPIED into each game, the way term.c is.  Every game and the
 * hub must be built from the same version of it; there is no version
 * negotiation and a mismatch will not be detected, it will just misbehave.
 * If you change anything here, rebuild everything.
 *
 *
 * HOW IT FITS TOGETHER
 *
 * NOTHING IS SHARED FOR WRITING, and only ONE process writes anything at all:
 *
 *   - Each game owns its own table, in the player's own directory
 *     (SYS$LOGIN:<GAME>.SCORES).  Same as it would with no hub at all, so a
 *     game still has high scores when run on its own.
 *   - THE HUB WRITES NOTHING.  It reads those same <GAME>.SCORES files and shows
 *     what is in them.
 *   - The hub owns the rendezvous file.  Games only ever read it.
 *
 * The reason no shared writable directory appears anywhere: an early version had
 * every game writing its table into one, which needed the directory to be
 * world-writable AND to carry a Default Protection ACE -- because on VMS a newly
 * created file inherits the *creating process's* default protection, so the first
 * player to record a score would otherwise make a file nobody else could write.
 * That is a lot of setup that fails silently and only on the day somebody logs in
 * under their own account.
 *
 * The fix for that was to stop the games sharing a directory, and it worked.  But
 * it was then taken one step too far: the hub also kept its own aggregated copies,
 * in <GAME>.BOARD files that only the mailbox messages ever filled in.  That cost
 * real data.  The board was empty every time the hub started somewhere new, even
 * with every score sitting in the same directory, and there was no way to rebuild
 * it short of retyping each line through scoresend.
 *
 * So the hub now reads the games' own tables.  There is still exactly one writer
 * per file -- the game that owns it -- which is the property that mattered; the
 * hub simply is not a writer of anything.  A reader cannot corrupt, cannot lose,
 * and is always current.
 *
 * Consequences worth knowing:
 *
 *   - A score set while the hub was not running IS on the board when it starts.
 *     That used to be a documented loss.
 *   - Under one shared login -- how a show runs -- there is nothing to configure.
 *     Under separate accounts the hub needs READ access to the players' tables,
 *     which is a far smaller thing than the write access the rejected design
 *     needed.
 *   - The board is a mirror of the games' tables, so there is no second ranking to
 *     disagree with them, and clearing the board means deleting a game's own
 *     <GAME>.SCORES.
 *
 * The mailbox message still carries the score itself, and is still worth having: it
 * says WHEN to look, which saves waiting out the hub's rescan interval in front of
 * an audience, and it carries the name for the "new high score" flash without the
 * hub having to diff two versions of a table to work out what changed.
 *
 * Nothing a game does depends on the hub answering.  See notify.h: every send
 * is non-blocking and every failure is silent.
 *
 *
 * RENDEZVOUS
 *
 * A VMS mailbox channel number is private to the process that created it, so
 * the hub publishes its mailbox *device name* (e.g. "_NODE$MBA1234:") in a
 * plain text file, and the games read that and $ASSIGN to it.  See
 * VMS_dev_notes/INTER_APP_MESSAGING.md, which explains why this rather than a
 * group logical name (that needs GRPNAM privilege).
 *
 * The file holds one line: the device name, nothing else.  The hub rewrites it
 * at startup and removes it on a clean exit.  A stale file left by a crash is
 * harmless -- $ASSIGN to a dead mailbox fails and the game gives up quietly.
 *
 * It defaults to SYS$LOGIN:, which means one shared login needs no setup at
 * all.  If the hub and the games ever run under different accounts, point
 * SCORE$RDV at a file the games can READ -- read access only, which is a far
 * smaller thing to arrange than a shared writable directory.
 */
#ifndef SCOREPROTO_H
#define SCOREPROTO_H

/* Bump this if the message layout or the file format changes.  The hub logs a
 * complaint and ignores messages that do not match, which turns "I forgot to
 * rebuild one game" from a mystery into a message on the screen. */
#define SCORE_PROTO_VERSION 1

/* Where the rendezvous file lives.  The hub writes it; games only read it.
 *
 * SYS$LOGIN: by default, so a single shared login -- which is how a show runs
 * -- needs nothing defined at all.  Override only if the hub and the games run
 * under different accounts:
 *
 *     $ DEFINE/SYSTEM SCORE$RDV DISK$SHOW:[PUBLIC]SCOREBOARD.RDV
 *
 * and make that file world-readable.  Read access, not write: no game ever
 * writes anything outside its own directory. */
#define SCORE_RDV_LOGICAL  "SCORE$RDV"
#define SCORE_RDV_DEFAULT  "SYS$LOGIN:"
#define SCORE_RENDEZVOUS   "SCOREBOARD.RDV"

/* Longest device name we will store or send: "_NODE$MBAnnnnn:" and room. */
#define SCORE_ADDR_LEN 44

/* A game's short tag, used as the score file name and shown on the board.
 * Uppercase, no spaces, no dots: it becomes part of an ODS-2 filename. */
#define SCORE_GAME_LEN 12

/* A player's name.  Twelve characters is a VMS username's limit and is about
 * as much as fits on the board next to a score. */
#define SCORE_NAME_LEN 13

/* The short "how" that sits beside a score: "WAVE 7", "LEVEL 12", "EXPERT
 * 4:21".  Each game decides what its own means; the hub only displays it. */
#define SCORE_DETAIL_LEN 16

/* How many entries a game's table keeps. */
#define SCORE_COUNT 8

/*
 * The mailbox message.  Fixed size, so maxmsg is constant and every read and
 * write moves a whole record.
 *
 * Deliberately plain ints and chars with no bitfields, no enums and no
 * pointers: this struct is written to a mailbox by one image and read by
 * another, and the two are compiled separately.  Keep it boring.
 *
 * It carries the score as well as the game tag even though the hub re-reads
 * the file anyway.  That is not redundancy for its own sake -- it lets the hub
 * show a "NEW HIGH SCORE" flash naming the player the instant it happens,
 * without having to diff two versions of the table to work out what changed.
 */
typedef struct {
    int  version;                        /* SCORE_PROTO_VERSION */
    int  kind;                           /* SCORE_MSG_* below   */
    long score;
    char game[SCORE_GAME_LEN];
    char name[SCORE_NAME_LEN];
    char detail[SCORE_DETAIL_LEN];
    int  place;                          /* 0 = top of the table */
} ScoreMsg;

/* Message kinds. No trailing comma on the last enumerator: DEC C rejects it. */
enum {
    SCORE_MSG_PLACED = 1,    /* a score made a game's table -- re-read it   */
    SCORE_MSG_PING,          /* "are you there"; the hub does not reply     */
    SCORE_MSG_RESCAN         /* re-read every table (an operator poked it)  */
};

/*
 * Where the files live.  Supplied by the host program's platform layer, and
 * declared here because everything in the contract needs it: score.c to find
 * its table, notify_*.c to find the rendezvous file, and the hub to find both.
 *
 * Directory prefixes, best first.  Each must ALREADY END in whatever the
 * platform needs so that <dir> + <name> is a valid path -- "SYS$COMMON:[SYSEXE]"
 * on VMS, "/some/dir/" on POSIX.  Getting that wrong is not a compile error and
 * shows up as a hub nobody can find, so normalise it in score_dirs() and let
 * everyone else simply concatenate.
 */
int score_dirs(const char **dirs, int max);

/*
 * The full path of the rendezvous file, supplied by the platform layer.
 *
 * One function returning the whole path rather than a directory that four
 * callers join a filename onto.  The joining version is what produced the one
 * integration bug this design has had so far: notify_*.c and the hub each
 * built the path their own way, disagreed about a trailing separator, and the
 * hub published its address somewhere no game ever looked.
 */
const char *score_rdv_path(void);

/* How deep the hub's mailbox queues.  Small on purpose: if the hub has fallen
 * so far behind that eight nudges are outstanding, dropping the ninth costs
 * nothing, because the next successful one makes it re-read the files and
 * catch up on everything at once. */
#define SCORE_MBX_DEPTH 8

#endif /* SCOREPROTO_H */
