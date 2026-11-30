/*
 * rdcuclfb.h - the fake lower edge (rdcuclfl.h) bound to the fake host
 * (rdcuclfh.h), so that a suite runs on both at once: an operation's
 * context and the instance's lock are the fake host's, a completion runs
 * in its deferred context, and an operation that may wait waits by the
 * fake host's waits, parking on a host with no thread (design record
 * 0002, section 12; roadmap task 2.1). DRAFT, as the contract is.
 *
 * Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
 */

#ifndef RDCUCLFB_H
#define RDCUCLFB_H

#include "rdcuclfl.h"
#include "rdcuclfh.h"

/* After FakeLeReset, which leaves none bound. */
void ClFbBind(void);

#endif /* RDCUCLFB_H */
