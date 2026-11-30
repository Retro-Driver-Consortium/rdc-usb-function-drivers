/*
 * rdcuclfw.h - the work stacks of the fake host with no thread (rdcuclfh.h,
 * "A host with no thread"; design record 0002, section 12; roadmap task
 * 2.1): a stack of its own for a host's work sequence, switched to and from
 * by the build host's own means, as a DOS host's assembly switches its own
 * (rdc-usb-core's record 0007, section 4.6). In a file of its own because
 * it includes the build host's headers, whose names the contract's base
 * types would meet. DRAFT, as the contract is.
 *
 * Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
 */

#ifndef RDCUCLFW_H
#define RDCUCLFW_H

typedef void (*CLFW_BODY)(void *context);

/* A stack whose first switch runs body(context), which never returns; NULL
   when it cannot be made. */
void *ClFwCreate(CLFW_BODY body, void *context);

/* From the caller's stack to w's, until w leaves. */
void ClFwEnter(void *w);

/* From w's own stack back to the stack that entered it last. */
void ClFwLeave(void *w);

/* w not running: its stack given back, whatever was parked on it dropped. */
void ClFwDestroy(void *w);

#endif /* RDCUCLFW_H */
