/*
 * rdcuaswp.h - the UAS WDM front end's pure part (rdcuaswp.c; design record
 * 0030, section 2.6; record 0037, section 4; record 0046, section 6.1): the
 * storage ids of a unit's device, and the plans and answers of a program's
 * SCSI and ATA pass-through and the SMART requests.
 *
 * Arrived from src/uas/uas_iu.h in the xHCI98 3.6.0.0 snapshot, by the range map
 * scripts/arrival-uas/uas-ranges.json: its declarations of the storage ids
 * and of pass-through and SMART (class W, uas_iu.h 173-190 and 343-560),
 * unchanged, with an include guard of its own and the include of
 * rdcuasiu.h, which gives the base types. The comments below are xHCI98's:
 * its uas_pdo.c is the candidate's (candidate/xhci98/uas), whose design the
 * front end's rdcuaspd.c follows, and "design record 13" is xHCI98's own.
 * The policy declarations arrived with their use (record 0046, section 4).
 *
 * Context: pure, any context; no lock.
 */

/* Policy helpers and vectors also arrived by the range map (record 0046,
   section 4, question 1240), with held UAS_BR bus names. */

#ifndef RDCUASWP_H
#define RDCUASWP_H

#include "rdcuasiu.h"

/*
 * Storage ids from the INQUIRY data of a LUN, as the class INFs on each
 * target match them (design in uas_pdo.c). Each builder writes ASCII into
 * out, NUL-separated and NUL-terminated (a MULTI_SZ for the list kinds),
 * returning the bytes written including the final NUL, or 0 when it does not
 * fit or the INQUIRY data is too short.
 */
#define UAS_ID_DEVICE           0
#define UAS_ID_HARDWARE         1
#define UAS_ID_COMPATIBLE       2
#define UAS_ID_INSTANCE         3
#define UAS_ID_TEXT             4

#define UAS_INQUIRY_LENGTH      36

ULONG UasBuildId(ULONG kind, const UCHAR *inquiry, ULONG inquiryLength,
                 const char *serial, ULONG lun, char *out, ULONG size);

#include "rdcuasbp.h"
/*
 * Task 36.22: the command size from the bus's answer to
 * IOCTL_RDCU_TRANSFER_POLICY (rdcu_xfer.h). `sent` says how the
 * request itself went; `reply` is the request structure as it came back
 * (read only when sent is UAS_POLICY_SENT_OK). Returns the size in bytes
 * - the bus's when its reply keeps the contract, 64 KiB otherwise - and
 * sets *source to the UAS_BR_TELE_SRC_* that says which.
 */
#define UAS_POLICY_SENT_OK          0UL /* the IRP succeeded              */
#define UAS_POLICY_SENT_UNSUPPORTED 1UL /* NOT_SUPPORTED, INVALID_DEVICE_
                                         * REQUEST: an older bus          */
#define UAS_POLICY_SENT_REFUSED     2UL /* INVALID_PARAMETER: the bus
                                         * refused the request's header  */
#define UAS_POLICY_SENT_FAILED      3UL /* anything else: removal, no
                                         * memory, no IRP                 */
#define UAS_POLICY_FALLBACK_BYTES   0x10000UL

struct _UAS_BR_POLICY;
ULONG UasPolicyValue(ULONG sent, const struct _UAS_BR_POLICY *reply,
                     PULONG source);

/*
 * Task 36.22, owner: Microsoft's per-device limit, the
 * MaximumTransferLength value (bytes) under
 * HKLM\SYSTEM\CurrentControlSet\Control\usbstor\VVVVPPPP (KB 2581464),
 * honoured for this one device over the bus's answer. `busBytes` and
 * `busSource` are what UasPolicyValue gave; `found` says whether the value
 * exists, `type` and `length` what it is, `value` its four bytes. Returns
 * the command size and sets *source (UAS_BR_TELE_SRC_DEVICE when the value
 * was taken, else busSource) and *why (UAS_DEVLIM_*). A value is taken only
 * when it is a four-byte REG_DWORD from 65535 to 2097152 - KB 2581464's
 * range, 65535 to 2097120, with its top widened to 2097152, which is what
 * the existing tools write for 2 MiB (owner) - and only when
 * the bus answered (UAS_BR_TELE_SRC_BUS): an older
 * bus, or a question that failed, keeps 64 KiB whatever the value says. A
 * taken value is rounded to the nearest 4 KiB, ties up, so it lands on the
 * contract's grid of 64 KiB to 2 MiB in 4 KiB steps: nearest moves a value
 * least (never by more than 2048 bytes, a tie going up), and takes
 * 65535 and 2097120 - Microsoft's spellings of 64 KiB and 2 MiB - and
 * 2097152 to 64 KiB and 2 MiB. It is a normalisation onto the grid, not a
 * byte ceiling: the size taken can exceed the value by up to 2048 bytes.
 * The bridge caps in use - 64 KiB, 120 KiB (240 sectors), 512 KiB, 1 MiB -
 * are on the grid already and do not move.
 */
#define UAS_DEVLIM_ABSENT           0UL /* no value: the bus's answer     */
#define UAS_DEVLIM_USED             1UL /* taken for this device          */
#define UAS_DEVLIM_TYPE             2UL /* not a four-byte REG_DWORD      */
#define UAS_DEVLIM_RANGE            3UL /* outside 65535 to 2097152       */
#define UAS_DEVLIM_NO_BUS           4UL /* valid, but the bus did not
                                         * answer: 64 KiB stands          */
#define UAS_DEVLIM_MIN_BYTES        65535UL
#define UAS_DEVLIM_MAX_BYTES        2097152UL
#define UAS_DEVLIM_REG_DWORD        4UL /* REG_DWORD, for the pure core   */

ULONG UasDeviceLimit(ULONG busBytes, ULONG busSource, ULONG found,
                     ULONG type, ULONG length, ULONG value, PULONG source,
                     PULONG why);

/*
 * Task 45.52 (design record 13 section 16): a program's SCSI and ATA
 * pass-through and the SMART requests the disk class driver sends down,
 * served by the LUN's PDO through the engine.
 *
 * The request headers are read and written at byte offsets, one layout
 * per pointer size, so one host build checks all three callers: the x86
 * driver's (UAS_PT_LAYOUT_32), a 64-bit process on the amd64 driver
 * (UAS_PT_LAYOUT_64) and a 32-bit process there (WOW64, the ..._32
 * structures: UAS_PT_LAYOUT_32 again). Offsets and sizes are the WDK 7.1
 * declarations' (ntddscsi.h); the driver asserts them against the DDK
 * structures where its headers carry them.
 *
 *   SCSI_PASS_THROUGH(_DIRECT)  32: 44 bytes, DataBufferOffset or
 *                               DataBuffer at 20 (4), SenseInfoOffset 24,
 *                               Cdb 28.  64: 56, at 24 (8), 32, Cdb 36.
 *   ATA_PASS_THROUGH_EX(_DIRECT) 32: 40, DataBufferOffset or DataBuffer
 *                               at 20 (4), PreviousTaskFile 24,
 *                               CurrentTaskFile 32.  64: 48, at 24 (8),
 *                               32, 40.
 */
#define UAS_PT_LAYOUT_32            0UL
#define UAS_PT_LAYOUT_64            1UL

#define UAS_PT_SCSI                 0UL /* IOCTL_SCSI_PASS_THROUGH        */
#define UAS_PT_SCSI_DIRECT          1UL /* IOCTL_SCSI_PASS_THROUGH_DIRECT */
#define UAS_PT_ATA                  2UL /* IOCTL_ATA_PASS_THROUGH         */
#define UAS_PT_ATA_DIRECT           3UL /* IOCTL_ATA_PASS_THROUGH_DIRECT  */

/* The checks' answers; the driver maps them to NTSTATUS. */
#define UAS_PT_OK                   0UL
#define UAS_PT_INVALID              1UL /* STATUS_INVALID_PARAMETER       */
#define UAS_PT_TOO_SMALL            2UL /* STATUS_BUFFER_TOO_SMALL        */
#define UAS_PT_UNKNOWN              3UL /* not this driver's: answered as
                                         * an unknown IOCTL               */

#define UAS_PT_SENSE_MAX            UAS_SENSE_MAX
#define UAS_PT_TIMEOUT_DEFAULT      30UL    /* seconds: 0 asks for this   */
#define UAS_PT_TIMEOUT_MAX          120UL   /* seconds: the clamp         */

/* ATA_PASS_THROUGH_EX AtaFlags (ntddscsi.h) the driver accepts. */
#define UAS_ATA_DRDY_REQUIRED       0x01UL
#define UAS_ATA_DATA_IN             0x02UL
#define UAS_ATA_DATA_OUT            0x04UL
#define UAS_ATA_48BIT               0x08UL
#define UAS_ATA_USE_DMA             0x10UL

/*
 * One request as the checks planned it. For the buffered forms the data
 * and sense regions are offsets in the system buffer; for the direct
 * forms DataPtrLo/Hi is the caller's pointer, which the driver locks.
 * The ATA forms keep the task files they sent, for the registers back.
 */
typedef struct _UAS_PT_PLAN {
    ULONG Kind;
    ULONG Layout;
    ULONG HeaderSize;
    ULONG Dir;                      /* UAS_DIR_*                          */
    ULONG DataOffset;
    ULONG DataLength;
    ULONG DataPtrLo;
    ULONG DataPtrHi;
    ULONG SenseOffset;
    ULONG SenseLength;
    ULONG RawTimeout;               /* caller seconds, before legacy policy */
    ULONG Timeout;                  /* seconds, clamped                   */
    ULONG CdbLength;
    UCHAR Cdb[16];
    UCHAR Prev[8];                  /* ATA: as sent                       */
    UCHAR Cur[8];
    ULONG Extend;                   /* ATA: 48-bit                        */
} UAS_PT_PLAN, *PUAS_PT_PLAN;

ULONG UasPtHeaderSize(ULONG kind, ULONG layout);

/*
 * Checks a request header in buf (the system buffer: inLength bytes of the
 * caller's input, max(inLength, outLength) long) and plans it, or refuses
 * it. maxTransfer is the LUN's MaximumTransferLength.
 */
ULONG UasPtPlan(ULONG kind, ULONG layout, const UCHAR *buf, ULONG inLength,
                ULONG outLength, ULONG maxTransfer, PUAS_PT_PLAN plan);

/* The timeout clamp: 0 is the default, the rest at most the maximum. */
/* Validated NT optical ingress supplies the probed PDT; all other
   ingress uses the legacy wrapper. Context: any. Locks: none required. */
ULONG UasPtPlanPdt(ULONG kind, ULONG layout, const UCHAR *buf, ULONG inLength,
                   ULONG outLength, ULONG maxTransfer, UCHAR pdt, PUAS_PT_PLAN plan);
ULONG UasPtTimeout(ULONG seconds);

/* 1 for a command that addresses other targets (COPY, COMPARE, COPY AND
 * VERIFY, every service action of 83h), which pass-through refuses. */
ULONG UasPtMultiTarget(UCHAR opcode);

/*
 * The ATA PASS-THROUGH (16) CDB for a task file (prev and cur, eight bytes
 * each as ATA_PASS_THROUGH_EX carries them), AtaFlags and a data length;
 * UAS_PT_OK or UAS_PT_INVALID. ckCond asks the drive's registers back; it
 * is honoured for a command with no data only.
 */
ULONG UasAtaCdb(ULONG flags, const UCHAR *prev, const UCHAR *cur,
                ULONG length, ULONG ckCond, PUCHAR cdb);

/*
 * The drive's registers from sense data: an ATA Status Return descriptor
 * (09h) in descriptor format, or fixed format with ASC/ASCQ 00h/1Dh.
 * prev and cur receive eight bytes each, in ATA_PASS_THROUGH_EX's order,
 * output meaning: [0] Error, [1] Count, [2..4] LBA, [5] Device, [6]
 * Status. UAS_ATAREG_PARTIAL: fixed format said an upper byte is non-zero,
 * which that format cannot carry.
 */
#define UAS_ATAREG_NONE             0UL
#define UAS_ATAREG_OK               1UL
#define UAS_ATAREG_PARTIAL          2UL

ULONG UasAtaRegsFromSense(const UCHAR *sense, ULONG length, PUCHAR prev,
                          PUCHAR cur);

/* SRB status values the outcome reads (srb.h). */
#define UAS_SRB_ABORTED             0x02
#define UAS_SRB_INVALID_REQUEST     0x06
#define UAS_SRB_NO_DEVICE           0x08
#define UAS_SRB_TIMEOUT             0x09

/* How a pass-through ends; the driver maps it to NTSTATUS. */
#define UAS_PTR_SUCCESS             0UL
#define UAS_PTR_TIMEOUT             1UL /* STATUS_IO_TIMEOUT              */
#define UAS_PTR_NO_DEVICE           2UL /* STATUS_NO_SUCH_DEVICE          */
#define UAS_PTR_BUSY                3UL /* STATUS_DEVICE_BUSY             */
#define UAS_PTR_INVALID             4UL /* STATUS_INVALID_PARAMETER       */
#define UAS_PTR_IO_ERROR            5UL /* STATUS_IO_DEVICE_ERROR         */
#define UAS_PTR_CANCELLED           7UL /* STATUS_CANCELLED               */
#define UAS_PTR_NOT_SUPPORTED       6UL /* STATUS_NOT_SUPPORTED           */

/*
 * Writes a finished request's outcome into buf (outLength bytes may be
 * returned) and returns UAS_PTR_*, with *information the bytes to return
 * (0 unless UAS_PTR_SUCCESS). srbStatus is the SRB's status without its
 * flag bits; sense and senseLength the autosense the engine copied (0 when
 * none); moved the bytes the data phase moved.
 */
ULONG UasPtResult(const UAS_PT_PLAN *plan, PUCHAR buf, ULONG outLength,
                  ULONG srbStatus, ULONG scsiStatus, ULONG moved,
                  const UCHAR *sense, ULONG senseLength,
                  PULONG information);

/*
 * The SMART requests as disk.sys sends them: IOCTL_SCSI_MINIPORT with an
 * SRB_IO_CONTROL (28 bytes: HeaderLength 0, Signature 4, Timeout 12,
 * ControlCode 16, ReturnCode 20, Length 24; ntddscsi.h) whose signature is
 * "SCSIDISK", and the program's SENDCMDINPARAMS after it (design record 13
 * section 16.9).
 */
#define UAS_SIOC_LENGTH             28UL
#define UAS_SIOC_SMART_VERSION      0x1B0500UL
#define UAS_SIOC_IDENTIFY           0x1B0501UL
#define UAS_SIOC_READ_ATTRIBS       0x1B0502UL
#define UAS_SIOC_READ_THRESHOLDS    0x1B0503UL
#define UAS_SIOC_ENABLE_SMART       0x1B0504UL
#define UAS_SIOC_DISABLE_SMART      0x1B0505UL
#define UAS_SIOC_RETURN_STATUS      0x1B0506UL
#define UAS_SIOC_AUTOSAVE           0x1B0507UL
#define UAS_SIOC_SAVE_ATTRIBS       0x1B0508UL
#define UAS_SIOC_OFFLINE_DIAGS      0x1B0509UL
#define UAS_SIOC_AUTO_OFFLINE       0x1B050AUL
#define UAS_SIOC_READ_LOG           0x1B050BUL
#define UAS_SIOC_WRITE_LOG          0x1B050CUL

#define UAS_SMART_IN_LENGTH         32UL    /* SENDCMDINPARAMS less bBuffer */
#define UAS_SMART_OUT_HEADER        16UL    /* SENDCMDOUTPARAMS less bBuffer */
#define UAS_SMART_VERSION_LENGTH    24UL    /* GETVERSIONINPARAMS            */

/* DRIVERSTATUS.bDriverError (ntdddisk.h). */
#define UAS_SMART_NO_ERROR          0UL
#define UAS_SMART_IDE_ERROR         1UL
#define UAS_SMART_INVALID_COMMAND   3UL
#define UAS_SMART_INVALID_BUFFER    4UL
#define UAS_SMART_NOT_SUPPORTED     9UL

/*
 * Checks the envelope in buf (inLength in, outLength out) and returns
 * UAS_PT_OK with *control, *timeout (seconds as sent) and *capacity (the
 * payload room the sender declared), or UAS_PT_INVALID for anything not a
 * SCSIDISK request (the dispatch then answers it as an unknown IOCTL) or
 * UAS_PT_TOO_SMALL.
 */
ULONG UasSiocCheck(const UCHAR *buf, ULONG inLength, ULONG outLength,
                   PULONG control, PULONG timeout, PULONG capacity);

typedef struct _UAS_SMART_PLAN {
    ULONG Control;
    ULONG DataLength;               /* data in, bytes; 0: none            */
    ULONG OutLength;                /* SENDCMDOUTPARAMS bytes returned on
                                     * success: 16 + data or 16 + 8       */
    ULONG ReturnRegs;               /* RETURN STATUS: IDEREGS back        */
    UCHAR Cur[8];                   /* the task file sent                 */
    UCHAR Cdb[16];
} UAS_SMART_PLAN, *PUAS_SMART_PLAN;

/*
 * Plans one SMART control code other than SMART_VERSION from the payload
 * (payloadIn bytes of SENDCMDINPARAMS) for a reply of at most replyRoom
 * bytes. Returns UAS_SMART_NO_ERROR, or the DRIVERSTATUS error to answer
 * with.
 */
ULONG UasSmartPlan(ULONG control, const UCHAR *payload, ULONG payloadIn,
                   ULONG replyRoom, PUAS_SMART_PLAN plan);

/* GETVERSIONINPARAMS, 24 bytes: version 1.1, one device, ATA IDENTIFY and
 * SMART; reserved bytes 0. */
VOID UasSmartVersion(PUCHAR out);

/*
 * Writes a SMART request's SENDCMDOUTPARAMS into out (room bytes) from its
 * outcome and returns UAS_PTR_*; *outBytes the SENDCMDOUTPARAMS bytes
 * written, *driverError the bDriverError given. data is the data-in the
 * drive sent (moved bytes).
 */
ULONG UasSmartResult(const UAS_SMART_PLAN *plan, PUCHAR out, ULONG room,
                     ULONG srbStatus, ULONG scsiStatus, ULONG moved,
                     const UCHAR *data, const UCHAR *sense,
                     ULONG senseLength, PULONG outBytes,
                     PULONG driverError);

/* The WDM policy result bounded by the pipe capacity and the command
   ceiling: 64 KiB on the I/O Supervisor side, RDCUUAS_COMMAND_MAX
   otherwise.
   Context: any. */
ULONG UasRequestKB(ULONG value);
ULONG UasPieceKB(ULONG value);
ULONG UasCommandLimit(ULONG policyBytes, ULONG pipeCeiling, ULONG iosKB);

#endif
