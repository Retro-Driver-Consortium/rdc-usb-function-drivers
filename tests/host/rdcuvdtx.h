/*
 * rdcuvdtx.h - threads that take turns, for the host test of the webcam's
 * WDM file (tests/host/rdcuvdtw.c): each system thread, work item and Low
 * callback the file under test makes runs on a thread of the host's own,
 * one at a time with the test, which hands the turn over and gets it back
 * when that thread waits or ends. So a wait blocks only its own thread and
 * every run is the same run. No kit header.
 *
 * Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
 */
#ifndef RDCUVDTX_H
#define RDCUVDTX_H

#define TX_MAX 128

/* Makes a thread that will run fn(arg) when first given the turn; its
   number, 1 to TX_MAX - 1, or 0 when none is left. The test is thread 0. */
int TxStart(void (*fn)(void *), void *arg);
/* The test gives thread id the turn and gets it back once that thread
   yields or ends. */
void TxRun(int id);
/* A thread gives the turn back to the test, and waits for its next turn. */
void TxYield(void);
/* A thread ends: the turn goes back to the test and the thread never runs
   again. */
void TxExit(void);
/* The thread holding the turn: 0 for the test. */
int TxCurrent(void);

#endif
