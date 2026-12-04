/* SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
 *
 * PortCls file accounting and capture-pin removal for the VMM kernel.
 * Remove9x closes create admission and calls shutdown to stop the glue.
 * Finish releases the front end's adapter references and calls PortCls.
 */
#ifndef RDCUMDWR_H
#define RDCUMDWR_H

#ifdef RDCUMD_SHARED_AUDIO
namespace RdcuMdShared {
#endif

struct MD_FILES;
struct MD_FILE_OPEN;

void RdcuMdWdFilesInit();
MD_FILES *RdcuMdWdFilesAllocate();
void RdcuMdWdFilesAttach(MD_FILES *files, PDEVICE_OBJECT fdo);
void RdcuMdWdWrapFiles(PDRIVER_OBJECT driver);
void RdcuMdWdArmHold(PDEVICE_OBJECT fdo);
NTSTATUS RdcuMdWdRemove9x(PDEVICE_OBJECT fdo, PIRP irp, BOOLEAN surprised,
                          void (*shutdown)(PDEVICE_OBJECT), PDRIVER_DISPATCH finish);

#ifdef RDCUMD_SHARED_AUDIO
BOOLEAN RdcuMdWdCreatesClosed(PDEVICE_OBJECT fdo);
void RdcuMdWdFilesPower(PDEVICE_OBJECT fdo, BOOLEAN down);
MD_FILE_OPEN *RdcuMdWdPinStream(PDEVICE_OBJECT fdo, ULONG pin, BOOLEAN capture);
void RdcuMdWdPinRelease(PDEVICE_OBJECT fdo, MD_FILE_OPEN *open);
void RdcuMdWdPinState(MD_FILE_OPEN *open, KSSTATE state);
void RdcuMdWdRemoveHold(PDEVICE_OBJECT fdo);
}
#endif
#endif
