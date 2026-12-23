/*
 * rdcumssc.h (WINUSB 1.4's usbscsi.h) - SCSI request interface between the USB mass storage code
 * and the operating system side (virtual SCSI adapter).
 */

/*
 * Changed on arrival in rdc-usb-function-drivers: src/usbscsi.h in the
 * WINUSB 1.4 NT-line snapshot as it stood at 1.3, with the declaration of
 * UsbScsiSlotHost (a virtual block target's name) left out, and the storage
 * class's entries, which WINUSB 1.4 declares in src/usbnt.h 381-387, placed at its
 * end (design record 0004, section 2). Every line of the sources is placed by
 * scripts/arrival/storage-ranges.json; the unchanged file is
 * candidate/usbnt/storage/usbscsi.h. The file's name takes the rdcu prefix
 * (roadmap question 31).
 * Since design record 0016's step 6 (section 19) the storage class's entries
 * are the glue's (rdcumssg.c), the four device reset entries replaced by
 * MscResetDevice, and the slot layer's calls for the glue and the host's
 * hooks are declared at the end, with the unit core's interface rdcumsun.h
 * included for them.
 * Since design record 0008, section 19, rdcumssn.h is included in place
 * of usbnt.h: the seam's statuses, levels and byte-order reads, its
 * services by the slot layer's own names. The glue is the host's, built
 * where the host is (record 0051). Since the interim seam's end
 * (rdc-usb-core's record 0056, step 11) that is so whether or not
 * RDCU_ON_CONTRACT is defined, and the seam's entries, which took USB_DEV,
 * are gone.
 */

#ifndef USBSCSI_H
#define USBSCSI_H

#include "rdcumssn.h"
#include "rdcumsun.h"

#define SCSI_MAX_SLOTS          8

/* SRB status values, identical to the NT definitions */
#define SRBST_SUCCESS           0x01
#define SRBST_ABORTED           0x02
#define SRBST_ERROR             0x04
#define SRBST_INVALID_REQUEST   0x06
#define SRBST_NO_DEVICE         0x08
#define SRBST_TIMEOUT           0x09
#define SRBST_SELECTION_TIMEOUT 0x0A
#define SRBST_BUS_RESET         0x0E
#define SRBST_DATA_OVERRUN      0x12
#define SRBST_INVALID_LUN       0x20
#define SRBST_INVALID_TARGET    0x21
#define SRBST_AUTOSENSE_VALID   0x80

#define SCSIST_GOOD             0x00
#define SCSIST_CHECK_CONDITION  0x02

#define SCSI_DIR_NONE           0
#define SCSI_DIR_IN             1
#define SCSI_DIR_OUT            2

typedef struct _SCSI_REQ SCSI_REQ;

struct _SCSI_REQ {
    UCHAR       Target;
    UCHAR       Lun;
    UCHAR       CdbLength;
    UCHAR       Direction;
    UCHAR       Cdb[16];
    void       *Data;           /* system virtual address */
    ULONG      *Pfn;            /* page frames of Data, or NULL */
    ULONG       PageOff;        /* offset of Data in its first page */
    ULONG       DataLength;
    ULONG       Transferred;
    UCHAR       SrbStatus;
    UCHAR       ScsiStatus;
    UCHAR       SenseLength;
    UCHAR       Internal;       /* 1 = prepare slot for removal, 2 = flush the device's cache, 3 = safe
                                   removal (UsbScsiRemove), behind the device's earlier requests, so it
                                   may complete later; 4 = a snapshot of the slots (record 0004, section
                                   11): Data receives one SCSI_SLOT_INFO for each slot from slot 0, as
                                   many whole entries as DataLength holds, Transferred their bytes, taken
                                   where the core's service runs and completed at once; Target and Lun
                                   0; SRBST_INVALID_REQUEST with no room for one; the result is the
                                   request's SrbStatus */
    UCHAR       Sense[18];
    USHORT      Pad2;
    void      (*Complete)(SCSI_REQ *Req);
    void       *Context;
    SCSI_REQ   *Next;
};

typedef struct _SCSI_SLOT_INFO {
    UCHAR       Present;
    UCHAR       DeviceType;
    UCHAR       Inquiry[36];
    UCHAR       DevIndex;       /* USB device, 0xFF if empty */
    UCHAR       Lun;
    UCHAR       Protocol;       /* interface protocol: 0x50 BOT, 0x62 UAS, 0/1 CBI */
    UCHAR       MediaReady;
    UCHAR       WriteProtect;
    UCHAR       Fixed;          /* reported as a fixed medium (Windows 2000 / XP, RemovableAsFixed) */
    UCHAR       Parts;          /* partitions on the medium */
    UCHAR       PlaceholderSeen; /* NT disk class may have cached synthetic geometry */
    ULONG       LastLba;        /* from the last READ CAPACITY, 0 if unknown */
    ULONG       BlockSize;
    ULONG       MaxXfer;        /* bytes per device command */
    ULONG       Identity;
    ULONG       MediaGen;       /* changes with every new medium */
    ULONG       LastLbaLow;     /* the last block's full address, low and high halves, for every medium; */
    ULONG       LastLbaHigh;    /* LastLba is FFFFFFFFh at or past 2 TB (record 0009, change S6) */
} SCSI_SLOT_INFO;

extern ULONG UsbScsiSlotCount;
extern ULONG UsbScsiDiskSlotCount;   /* 0 = the slots not split; else the slots a disk takes, 0 to this
                                   less one, the rest of UsbScsiSlotCount for the units that are not disks */
extern ULONG UsbScsiFixedMode;  /* Windows 2000 / XP: 0 removable media stay removable, 1 fixed with more
                                   than one partition, 2 always fixed (RemovableAsFixed) */
extern ULONG UsbScsiPollMs;     /* set before the first attach: removable units polled with TEST UNIT READY
                                   at this interval, 0 = not beyond UsbScsiFixedMode's poll */

void    UsbScsiInit(void);
/* After UsbScsiInit, before the first attach: its slots for disks alone, the targets past them, to
   SCSI_MAX_SLOTS, for the units that are not disks (design record 0029, section 11.3). */
void    UsbScsiSplitSlots(void);
void    UsbScsiQueue(SCSI_REQ *Req);
BOOLEAN UsbScsiExecute(SCSI_REQ *Req);          /* worker context, FALSE = completes later */
/* where the core's service runs, as a device's detach frees what a slot points at; from another
   thread, the internal request 4's snapshot (record 0004, section 11) */
void    UsbScsiGetSlot(int Slot, SCSI_SLOT_INFO *Info);
/* The slot's unit (rdcumsun.h), NULL when the slot holds none: for a host
   that runs the unit core's requests itself (RDCUMSBV.VXD, record 0049). */
struct _RDCUMS_UNIT *UsbScsiSlotUnit(int Slot);
void    UsbScsiFreeze(void);
int     UsbScsiEject(int Slot);                 /* USB_OK, or why the slot was not made ready for removal */
int     UsbScsiSync(int Slot);                  /* SYNCHRONIZE CACHE to the slot's device, USB_OK or USB_ERR_* */
int     UsbScsiRemove(int Slot);                /* flush, allow removal, stop and eject; USB_OK or USB_ERR_* */
int     UsbScsiSlotPresent(int Slot);
void    UsbScsiPlaceholder(ULONG Parts);        /* NT 3.x / 4.0: partition devices per slot (MaxPartitions) */

/* partitions on a medium (MBR primary and logical, GPT; 0: no partition table).  Read puts Count
   blocks from Lba into Buf (BufSize bytes, also used by the caller of UsbCountPartitions) */
typedef BOOLEAN (*PART_READ)(void *Ctx, ULONG Lba, ULONG Count, UCHAR *Buf);
UCHAR   UsbCountPartitions(PART_READ Read, void *Ctx, UCHAR *Buf, ULONG BufSize, ULONG Bs, ULONG Blocks);
/* sector 0 has a disk signature (or is a GPT protective MBR); reads it into Buf */
BOOLEAN UsbSignedDisk(PART_READ Read, void *Ctx, UCHAR *Buf);

/* OS side: the medium of a slot went away or a (possibly different) one arrived;
   file systems still mounted on it must re-verify the volume before trusting
   anything they have cached */
void    OsScsiMediaChange(int Slot);

/* The storage class's entries (WINUSB 1.4 src/usbnt.h 381-387) are the glue's,
   the host's, declared where the host builds it (record 0051; design record 0016,
   section 19) */

/* The slot layer's, for the glue: an attach of the unit core begun and ended (each unit
   that arrived placed, its partitions counted and the system told; each that left told),
   a detach ended (each slot let go told), and the service (the queue, then the media
   work in the order of the slots) */
void    RdcuMsSlAttachBegin(void);
void    RdcuMsSlAttachEnd(void);
void    RdcuMsSlDetachEnd(void);
void    RdcuMsSlService(void);

/* The host's hooks of the slot layer (record 0016, section 5, question 307), the glue's:
   the lock of UsbScsiQueue's queue, taken from any context and never held
   long, and the wake of the executor that runs the layer's service; and the number by
   which the host names a unit's device (SCSI_SLOT_INFO's DevIndex, the log), from its
   instance's handle (record 0016, section 2) */
void   *RdcuMsSlLock(void);
void    RdcuMsSlUnlock(void *Token);
void    RdcuMsSlWake(void);
UCHAR   RdcuMsSlDevice(RDCUCL_HOST *Host);

#endif
