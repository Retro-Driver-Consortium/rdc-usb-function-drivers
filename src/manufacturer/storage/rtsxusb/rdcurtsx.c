/*
 * rtsxusb.c - Realtek USB card readers with the vendor specific protocol
 * (RTS5129 "USB2.0-CRW" 0BDA:0129, RTS5139 0BDA:0139, RTS5179 0BDA:0140).
 * Most other Realtek USB readers are plain mass storage devices and need
 * nothing extra.
 *
 * The reader is driven through register command packets on the bulk pipes
 * (header "RTCR", read/write/check register commands, optional data stage);
 * the SD card logic is sdcard.c.  Register map and sequences follow the
 * reader's published programming model as used by the Linux rtsx_usb and
 * rtsx_usb_sdmmc drivers.
 */

/*
 * rdcurtsx.c (WINUSB 1.4-pre's rtsxusb.c): the Realtek USB card readers of
 * the manufacturer set (design record 0022, sections 6 and 14; roadmap
 * task 13.1), on the class-driver contract (src/include): a reader is an
 * instance of the class table RdcuRtsxClass, bound by its vendor and
 * product ids to its vendor-specific interface, and its card the target
 * unit of rdcusdcd.c. Every line of the source is placed by
 * scripts/arrival-rtsx/rtsx-ranges.json: the transfers waited for over the
 * lower edge (rdcuclsx.h), the vendor requests by RdcuClDevControl, the
 * buffers the contract's memory, WINUSB 1.4-pre's reader table, usbtree's
 * function bit, its setting DisableSd (roadmap question 998) and the
 * unused ping-pong buffer write left out, and one change of behaviour, an
 * edit of the map with its reason: each SD request first reads whether a
 * card is in the slot and answers SD_ENOMEDIUM when none is, as WINUSB
 * 1.4-pre's PCI reader does (rtsxpci.c's HRequest), so that a card pulled
 * during a transfer is seen at the next request of sdcard.c's tries
 * (record 0022, section 11, risk 4; roadmap question 997). And, the
 * contract's own rules: a device reset's restore opens the pipes alone,
 * the work setting the chip and the card up again after the reset's end
 * (its gate refuses transfers until then), and told to the card only for
 * the reset still current; a register's answer shorter than its registers
 * is refused, and the chip's set-up checks each read; and no buffer whose
 * transfer the layer below keeps is written again (record 0022, section
 * 14).
 *
 * Context: every entry in work context, one at a time on the instance's
 * executor; the card's requests run there too, from the target unit's
 * queue (rdcusdcd.c's SdWork).
 */

#include "rdcuclut.h"
#include "rdcuclsx.h"
#include "rdcusdcd.h"

/* command packet */
#define READ_REG_CMD        0
#define WRITE_REG_CMD       1
#define CHECK_REG_CMD       2
#define PACKET_TYPE         4
#define CNT_H               5
#define CNT_L               6
#define STAGE_FLAG          7
#define CMD_OFFSET          8
#define SEQ_WRITE_DATA_OFFSET 12
#define BATCH_CMD           0
#define SEQ_READ            1
#define SEQ_WRITE           2
#define STAGE_R             0x01
#define STAGE_DI            0x02
#define STAGE_DO            0x04
#define MODE_C              0x00
#define MODE_CR             STAGE_R
#define MODE_CDIR           (STAGE_R | STAGE_DI)
#define MODE_CDOR           (STAGE_R | STAGE_DO)
#define IOBUF_SIZE          1024

/* registers */
#define FPDCTL              0xFC00
#define HW_VERSION          0xFC01
#define CLK_DIV             0xFC03
#define SFSM_ED             0xFC04
#define SSC_DIV_N_0         0xFC07
#define SSC_CTL1            0xFC09
#define SSC_CTL2            0xFC0A
#define CFG_MODE            0xFC0E
#define CFG_MODE_1          0xFC0F
#define CD_DEGLITCH_WIDTH   0xFC20
#define CD_DEGLITCH_EN      0xFC21
#define SD_VPCLK0_CTL       0xFC2A
#define CARD_CLK_SOURCE     0xFC2E
#define SYS_DUMMY0          0xFC30
#define CARD_SHARE_MODE     0xFD51
#define CARD_DRIVE_SEL      0xFD52
#define CARD_STOP           0xFD53
#define CARD_OE             0xFD54
#define CARD_GPIO           0xFD56
#define SD30_DRIVE_SEL      0xFD57
#define CARD_DMA1_CTL       0xFD5C
#define CARD_DATA_SOURCE    0xFD5D
#define CARD_SELECT         0xFD5E
#define CARD_PULL_CTL1      0xFD60
#define CARD_PULL_CTL2      0xFD61
#define CARD_PULL_CTL3      0xFD62
#define CARD_PULL_CTL4      0xFD63
#define CARD_PULL_CTL5      0xFD64
#define CARD_PULL_CTL6      0xFD65
#define CARD_EXIST          0xFD6F
#define CARD_INT_PEND       0xFD71
#define CARD_CLK_EN         0xFD79
#define CARD_PWR_CTL        0xFD7A
#define LDO_POWER_CFG       0xFD7B
#define OCPSTAT             0xFD83
#define SD_CFG1             0xFDA0
#define SD_CFG2             0xFDA1
#define SD_STAT1            0xFDA3
#define SD_BUS_STAT         0xFDA5
#define SD_PAD_CTL          0xFDA6
#define SD_SAMPLE_POINT_CTL 0xFDA7
#define SD_PUSH_POINT_CTL   0xFDA8
#define SD_CMD0             0xFDA9
#define SD_CMD1             0xFDAA
#define SD_CMD2             0xFDAB
#define SD_CMD3             0xFDAC
#define SD_CMD4             0xFDAD
#define SD_BYTE_CNT_L       0xFDAF
#define SD_BYTE_CNT_H       0xFDB0
#define SD_BLOCK_CNT_L      0xFDB1
#define SD_BLOCK_CNT_H      0xFDB2
#define SD_TRANSFER         0xFDB3
#define SD_DATA_STATE       0xFDB6
#define HS_VCONTROL         0xFE26
#define HS_VSTAIN           0xFE27
#define HS_VLOADM           0xFE28
#define MC_FIFO_CTL         0xFF02
#define MC_DMA_CTL          0xFF10
#define MC_DMA_TC0          0xFF11
#define MC_DMA_TC1          0xFF12
#define MC_DMA_TC2          0xFF13
#define MC_DMA_TC3          0xFF14
#define MC_DMA_RST          0xFF15
#define PPBUF_BASE2         0xFA00

/* values */
#define SD_CD               0x01
#define SD_WP               0x08
#define POWER_OFF           0x03
#define PARTIAL_POWER_ON    0x02
#define POWER_ON            0x00
#define POWER_MASK          0x03
#define LDO3318_PWR_MASK    0x0C
#define LDO_ON              0x00
#define LDO_SUSPEND         0x08
#define FORCE_LDO_POWERB    0x60
#define CLK_CHANGE          0x80
#define SSC_POWER_MASK      0x01
#define SSC_POWER_ON        0x00
#define SSC_RSTB            0x80
#define SSC_8X_EN           0x40
#define SSC_SEL_4M          0x10
#define SSC_DEPTH_MASK      0x03
#define SSC_DEPTH_2M        0x01
#define SSC_DEPTH_512K      0x03
#define XTAL_FREE           0x80
#define CLK_MODE_MASK       0x03
#define CLK_MODE_NON_XTAL   0x01
#define RTS5179             0x02
#define NYET_EN             0x01
#define NYET_MSAK           0x01
#define SD30_DRIVE_MASK     0x07
#define SD20_DRIVE_MASK     0x03
#define DRIVER_TYPE_D       0x01
#define XD_CD_DEGLITCH_EN   0x04
#define CARD_SHARE_LQFP_SEL 0x04
#define CARD_SHARE_MASK     0x03
#define CARD_SHARE_SD       0x01
#define SD_CLK_EN           0x04
#define SD_MOD_SEL          2
#define SD_OUTPUT_EN        0x04
#define SD_STOP             0x04
#define SD_CLR_ERR          0x40
#define PINGPONG_BUFFER     0x01
#define RING_BUFFER         0x00
#define EXTEND_DMA1_ASYNC_SIGNAL 0x02
#define XD_INT              0x10
#define MS_INT              0x08
#define SD_INT              0x04
#define SD_TRANSFER_START   0x80
#define SD_TRANSFER_END     0x40
#define SD_STAT_IDLE        0x20
#define SD_TRANSFER_ERR     0x10
#define SD_TM_AUTO_WRITE_3  0x01
#define SD_TM_AUTO_WRITE_2  0x0A
#define SD_TM_AUTO_READ_3   0x05
#define SD_TM_CMD_RSP       0x08
#define SD_TM_NORMAL_READ   0x0C
#define SD_CLK_DIVIDE_0     0x00
#define SD_CLK_DIVIDE_128   0x80
#define SD_CLK_DIVIDE_MASK  0xC0
#define SD_BUS_WIDTH_1BIT   0x00
#define SD_BUS_WIDTH_4BIT   0x01
#define SD_20_MODE          0x00
#define SD_NO_CALCULATE_CRC7 0x80
#define SD_NO_CHECK_CRC7    0x04
#define SD_RSP_LEN_0        0x00
#define SD_RSP_LEN_6        0x01
#define SD_RSP_TYPE_R0      0x04
#define SD_RSP_TYPE_R1      0x01
#define SD_RSP_TYPE_R1b     0x09
#define SD_RSP_TYPE_R2      0x02
#define SD_RSP_TYPE_R3      0x05
#define SD_CRC7_ERR         0x80
#define CRC_FIX_CLK         0x00
#define SD30_VAR_CLK0       0x04
#define SAMPLE_VAR_CLK1     0x20
#define SD20_TX_14_AHEAD    0x10
#define SD20_TX_SEL_MASK    0x10
#define SD20_RX_14_DELAY    0x08
#define SD20_RX_SEL_MASK    0x08
#define SD20_RX_POS_EDGE    0x00
#define FIFO_FLUSH          0x01
#define DMA_RESET           0x01
#define DMA_DIR_TO_CARD     0x00
#define DMA_DIR_FROM_CARD   0x02
#define DMA_EN              0x01
#define DMA_512             (2 << 2)
#define DMA_PACK_SIZE_MASK  0x0C
#define MIN_DIV_N           60
#define MAX_DIV_N           120
#define CLK_DIV_1           0x00
#define CLK_DIV_4           0x02
#define LQFP48              1

#define XFER_MAX            0x10000     /* data bounce buffer: 128 blocks */

/* USB 2.0, 9.4 and 9.6 */
#define RTSX_DT_STRING      0x03
#define RTSX_DT_INTERFACE   0x04
#define RTSX_DT_ENDPOINT    0x05
#define RTSX_EP_BULK        2

/* A reader: an instance of the class table (rdcuclen.h) */
typedef struct RdcuClInst RTSX_USB;

struct RdcuClInst {
    RDCUCL_HOST *Host;
    RDCUCL_DEV *Dev;
    UCHAR       Iface, Alt, Resetting;
    RDCUCL_PIPE *Out, *In;
    RDCUCL_SYNC Sync;               /* the bulk pipes' transfers, waited for (rdcuclsx.h) */
    UCHAR      *Cmd;
    UCHAR      *Rsp;
    UCHAR      *Data;
    ULONG       CmdIdx;
    UCHAR       Package;
    UCHAR       Is5179;
    UCHAR       Power;
    ULONG       CurClk;             /* MHz of the SSC */
    SD_CARD    *Card;
    char        Name[24];
    USHORT      Vendor, Product;    /* for the log */
    UCHAR       Kept;               /* a transfer kept by the layer below at a close: the memory is its */
    UCHAR       Reinit;             /* a reset ended: the chip and the card to be set up again by the work,
                                       under the lock (the reset's restore may send no transfer) */
    ULONG       ResetGen;           /* resets begun, under the lock */
    ULONG       ReinitGen;          /* the reset whose end asked for Reinit, under the lock */
};

/* ------------------------------------------------------------------ */
/* transport                                                           */
/* ------------------------------------------------------------------ */
/* A transfer's status as an SD result: the reader gone when the device
   went, the instance is being detached or a transfer of it is kept (the
   lower edge's drain rule; rdcuclsx.h) */
static int Err(RTSX_USB *u, RDCUCL_STATUS r)
{
    return (r == RDCUCL_E_GONE || r == RDCUCL_E_KEPT || u->Sync.Detached || u->Sync.Kept) ? SD_ENODEV :
           r == RDCUCL_E_TIMEOUT ? SD_ETIMEOUT : SD_EIO;
}

/* A transfer of the reader kept by the layer below (rdcuclle.h, the drain
   rule): its buffers are the layer below's for the run, and no command is
   built in them again; every builder and sender below asks */
static BOOLEAN Held(RTSX_USB *u)
{
    return (BOOLEAN)(u->Sync.Kept || u->Kept);
}

static void InitCmd(RTSX_USB *u)
{
    if (Held(u)) return;
    u->Cmd[0] = 'R'; u->Cmd[1] = 'T'; u->Cmd[2] = 'C'; u->Cmd[3] = 'R';
    u->Cmd[PACKET_TYPE] = BATCH_CMD;
    u->CmdIdx = 0;
}

static void AddCmd(RTSX_USB *u, UCHAR type, USHORT reg, UCHAR mask, UCHAR data)
{
    ULONG i;
    if (Held(u) || u->CmdIdx >= (IOBUF_SIZE - CMD_OFFSET) / 4) return;
    i = CMD_OFFSET + u->CmdIdx * 4;
    u->Cmd[i++] = (UCHAR)(((type & 3) << 6) | ((reg >> 8) & 0x3F));
    u->Cmd[i++] = (UCHAR)reg;
    u->Cmd[i++] = mask;
    u->Cmd[i] = data;
    u->CmdIdx++;
}

static void ClearFsmErr(RTSX_USB *u);

static int SendCmd(RTSX_USB *u, UCHAR flag, ULONG ms)
{
    ULONG got = 0;
    RDCUCL_STATUS r;
    if (Held(u)) return SD_ENODEV;
    u->Cmd[CNT_H] = (UCHAR)(u->CmdIdx >> 8);
    u->Cmd[CNT_L] = (UCHAR)u->CmdIdx;
    u->Cmd[STAGE_FLAG] = flag;
    r = RdcuClSyncTransfer(&u->Sync, u->Out, u->Cmd, u->CmdIdx * 4 + CMD_OFFSET, 0, ms < 600 ? 600 : ms, &got);
    if (r != RDCUCL_OK) {
        if (Err(u, r) != SD_ENODEV) ClearFsmErr(u);
        return Err(u, r);
    }
    return SD_OK;
}

static int GetRsp(RTSX_USB *u, ULONG len, ULONG ms)
{
    ULONG got = 0;
    RDCUCL_STATUS r = RdcuClSyncTransfer(&u->Sync, u->In, u->Rsp, (len + 3) & ~3UL, RDCUCL_XF_SHORT_OK,
                                         ms < 600 ? 600 : ms, &got);
    if (r != RDCUCL_OK) return Err(u, r);
    /* the answer may leave out the padding to four bytes, not a register */
    return got >= len ? SD_OK : SD_EIO;
}

static int Ep0Write(RTSX_USB *u, USHORT reg, UCHAR mask, UCHAR data)
{
    USHORT a = (USHORT)(reg | (3 << 14));
    UCHAR setup[8];
    ULONG got = 0;
    RDCUCL_STATUS r;
    setup[0] = 0x40;                /* host to device, vendor, device (USB 2.0, 9.3.1) */
    setup[1] = 0x00;
    RdcuClUtPut16(setup + 2, (USHORT)((a >> 8) | (a << 8)));
    RdcuClUtPut16(setup + 4, (USHORT)(mask | (data << 8)));
    RdcuClUtPut16(setup + 6, 0);
    r = RdcuClDevControl(u->Dev, setup, NULL, 0, 200, &got);
    return r == RDCUCL_OK ? SD_OK : Err(u, r);
}

static void ClearFsmErr(RTSX_USB *u)
{
    Ep0Write(u, SFSM_ED, 0xF8, 0xF8);
}

static int WriteReg(RTSX_USB *u, USHORT reg, UCHAR mask, UCHAR data)
{
    InitCmd(u);
    AddCmd(u, WRITE_REG_CMD, reg, mask, data);
    return SendCmd(u, MODE_C, 100);
}

static int ReadReg(RTSX_USB *u, USHORT reg, UCHAR *data)
{
    int r;
    *data = 0;
    InitCmd(u);
    AddCmd(u, READ_REG_CMD, reg, 0, 0);
    r = SendCmd(u, MODE_CR, 100);
    if (r == SD_OK) r = GetRsp(u, 1, 100);
    if (r == SD_OK) *data = u->Rsp[0];
    return r;
}

/* sequential register write / read (the ping-pong buffer) */
static int SeqHdr(RTSX_USB *u, USHORT addr, USHORT len, UCHAR type)
{
    if (Held(u)) return 0;
    u->Cmd[0] = 'R'; u->Cmd[1] = 'T'; u->Cmd[2] = 'C'; u->Cmd[3] = 'R';
    u->Cmd[PACKET_TYPE] = type;
    u->Cmd[5] = (UCHAR)(len >> 8);
    u->Cmd[6] = (UCHAR)len;
    u->Cmd[STAGE_FLAG] = (UCHAR)(type == SEQ_WRITE ? 0 : STAGE_R);
    u->Cmd[8] = (UCHAR)(addr >> 8);
    u->Cmd[9] = (UCHAR)addr;
    u->Cmd[10] = u->Cmd[11] = 0;
    return 0;
}

static int ReadPpbuf(RTSX_USB *u, UCHAR *buf, USHORT len)
{
    ULONG got = 0, al = len & ~3UL, i;
    RDCUCL_STATUS x;
    int r;
    if (Held(u)) return SD_ENODEV;
    if (al) {
        SeqHdr(u, PPBUF_BASE2, len, SEQ_READ);
        x = RdcuClSyncTransfer(&u->Sync, u->Out, u->Cmd, 12, 0, 600, &got);
        if (x != RDCUCL_OK) return Err(u, x);
        x = RdcuClSyncTransfer(&u->Sync, u->In, u->Rsp, al, RDCUCL_XF_SHORT_OK, 600, &got);
        if (x != RDCUCL_OK) return Err(u, x);
        if (got != al) return SD_EIO;
        RdcuClUtCopy(buf, u->Rsp, al);
    }
    for (i = al; i < len; i++) {
        r = ReadReg(u, (USHORT)(PPBUF_BASE2 + i), buf + i);
        if (r != SD_OK) return r;
    }
    return SD_OK;
}

static int CardStatus(RTSX_USB *u, USHORT *status)
{
    int r;
    InitCmd(u);
    AddCmd(u, READ_REG_CMD, CARD_EXIST, 0, 0);
    AddCmd(u, READ_REG_CMD, OCPSTAT, 0, 0);
    r = SendCmd(u, MODE_CR, 100);
    if (r == SD_OK) r = GetRsp(u, 2, 100);
    if (r != SD_OK) return r;
    *status = (USHORT)(((u->Rsp[0] >> 2) & 0x0F) | ((u->Rsp[1] & 0x03) << 4));
    return SD_OK;
}

static int WritePhy(RTSX_USB *u, UCHAR addr, UCHAR val)
{
    InitCmd(u);
    AddCmd(u, WRITE_REG_CMD, HS_VSTAIN, 0xFF, val);
    AddCmd(u, WRITE_REG_CMD, HS_VCONTROL, 0xFF, (UCHAR)(addr & 0x0F));
    AddCmd(u, WRITE_REG_CMD, HS_VLOADM, 0xFF, 0x00);
    AddCmd(u, WRITE_REG_CMD, HS_VLOADM, 0xFF, 0x00);
    AddCmd(u, WRITE_REG_CMD, HS_VLOADM, 0xFF, 0x01);
    AddCmd(u, WRITE_REG_CMD, HS_VCONTROL, 0xFF, (UCHAR)((addr >> 4) & 0x0F));
    AddCmd(u, WRITE_REG_CMD, HS_VLOADM, 0xFF, 0x00);
    AddCmd(u, WRITE_REG_CMD, HS_VLOADM, 0xFF, 0x00);
    AddCmd(u, WRITE_REG_CMD, HS_VLOADM, 0xFF, 0x01);
    return SendCmd(u, MODE_C, 100);
}

static void ClearError(RTSX_USB *u)
{
    Ep0Write(u, CARD_STOP, SD_STOP | SD_CLR_ERR, SD_STOP | SD_CLR_ERR);
    Ep0Write(u, MC_FIFO_CTL, FIFO_FLUSH, FIFO_FLUSH);
    Ep0Write(u, MC_DMA_RST, DMA_RESET, DMA_RESET);
    ClearFsmErr(u);
}

/* ------------------------------------------------------------------ */
/* chip set-up                                                         */
/* ------------------------------------------------------------------ */
static int ResetChip(RTSX_USB *u)
{
    UCHAR val = 0;
    int r;
    InitCmd(u);
    if (u->Package == LQFP48) {
        AddCmd(u, WRITE_REG_CMD, CARD_PWR_CTL, LDO3318_PWR_MASK, LDO_SUSPEND);
        AddCmd(u, WRITE_REG_CMD, CARD_PWR_CTL, FORCE_LDO_POWERB, FORCE_LDO_POWERB);
        AddCmd(u, WRITE_REG_CMD, CARD_PULL_CTL1, 0x30, 0x10);
        AddCmd(u, WRITE_REG_CMD, CARD_PULL_CTL5, 0x03, 0x01);
        AddCmd(u, WRITE_REG_CMD, CARD_PULL_CTL6, 0x0C, 0x04);
    }
    AddCmd(u, WRITE_REG_CMD, SYS_DUMMY0, NYET_MSAK, NYET_EN);
    AddCmd(u, WRITE_REG_CMD, CD_DEGLITCH_WIDTH, 0xFF, 0x08);
    AddCmd(u, WRITE_REG_CMD, CD_DEGLITCH_EN, XD_CD_DEGLITCH_EN, 0x00);
    AddCmd(u, WRITE_REG_CMD, SD30_DRIVE_SEL, SD30_DRIVE_MASK, DRIVER_TYPE_D);
    AddCmd(u, WRITE_REG_CMD, CARD_DRIVE_SEL, SD20_DRIVE_MASK, 0x00);
    AddCmd(u, WRITE_REG_CMD, LDO_POWER_CFG, 0xE0, 0x00);
    if (u->Is5179) AddCmd(u, WRITE_REG_CMD, CARD_PULL_CTL5, 0x03, 0x01);
    AddCmd(u, WRITE_REG_CMD, CARD_DMA1_CTL, EXTEND_DMA1_ASYNC_SIGNAL, EXTEND_DMA1_ASYNC_SIGNAL);
    AddCmd(u, WRITE_REG_CMD, CARD_INT_PEND, XD_INT | MS_INT | SD_INT, XD_INT | MS_INT | SD_INT);
    r = SendCmd(u, MODE_C, 100);
    if (r != SD_OK) return r;
    r = ReadReg(u, CFG_MODE, &val);
    if (r != SD_OK) return r;
    if ((val & XTAL_FREE) || (val & CLK_MODE_MASK) == CLK_MODE_NON_XTAL) {
        r = WritePhy(u, 0xC2, 0x7C);                    /* non-crystal mode */
    }
    return r;
}

static int InitChip(RTSX_USB *u)
{
    UCHAR val = 0;
    int r;
    ClearFsmErr(u);
    r = WriteReg(u, FPDCTL, SSC_POWER_MASK, SSC_POWER_ON);
    if (r != SD_OK) return r;
    RdcuClStall(200);
    r = WriteReg(u, CLK_DIV, CLK_CHANGE, 0);
    if (r != SD_OK) return r;
    r = ReadReg(u, HW_VERSION, &val);
    if (r != SD_OK) return r;
    r = ReadReg(u, CARD_SHARE_MODE, &val);
    if (r != SD_OK) return r;
    u->Package = (UCHAR)((val & CARD_SHARE_LQFP_SEL) ? LQFP48 : 0);
    r = ReadReg(u, CFG_MODE_1, &val);
    if (r != SD_OK) return r;
    u->Is5179 = (UCHAR)((val & RTS5179) != 0);
    return ResetChip(u);
}

static int PullCtl(RTSX_USB *u, BOOLEAN on)
{
    static const UCHAR lqfpOn[6] = { 0xAA, 0xAA, 0xA9, 0x55, 0x55, 0xA5 };
    static const UCHAR lqfpOff[6] = { 0x55, 0x55, 0x95, 0x55, 0x55, 0xA5 };
    static const UCHAR qfnOn[6] = { 0xA5, 0x9A, 0xA5, 0x9A, 0x65, 0x5A };
    static const UCHAR qfnOff[6] = { 0x65, 0x55, 0x95, 0x55, 0x56, 0x59 };
    const UCHAR *t = u->Package == LQFP48 ? (on ? lqfpOn : lqfpOff) : (on ? qfnOn : qfnOff);
    int i;
    InitCmd(u);
    for (i = 0; i < 6; i++) AddCmd(u, WRITE_REG_CMD, (USHORT)(CARD_PULL_CTL1 + i), 0xFF, t[i]);
    return SendCmd(u, MODE_C, 100);
}

static int RxPowerOn(RTSX_USB *u)
{
    int r;
    InitCmd(u);
    AddCmd(u, WRITE_REG_CMD, CARD_SELECT, 0x07, SD_MOD_SEL);
    AddCmd(u, WRITE_REG_CMD, CARD_SHARE_MODE, CARD_SHARE_MASK, CARD_SHARE_SD);
    AddCmd(u, WRITE_REG_CMD, CARD_CLK_EN, SD_CLK_EN, SD_CLK_EN);
    r = SendCmd(u, MODE_C, 100);
    if (r == SD_OK) r = PullCtl(u, TRUE);
    if (r == SD_OK) r = WriteReg(u, CARD_PWR_CTL, POWER_MASK, PARTIAL_POWER_ON);
    if (r != SD_OK) return r;
    (void)RdcuClSleep(u->Host, 1);
    InitCmd(u);
    AddCmd(u, WRITE_REG_CMD, CARD_PWR_CTL, POWER_MASK | LDO3318_PWR_MASK, POWER_ON | LDO_ON);
    AddCmd(u, WRITE_REG_CMD, CARD_OE, SD_OUTPUT_EN, SD_OUTPUT_EN);
    return SendCmd(u, MODE_C, 100);
}

static int RxPowerOff(RTSX_USB *u)
{
    int r;
    InitCmd(u);
    AddCmd(u, WRITE_REG_CMD, CARD_CLK_EN, SD_CLK_EN, 0);
    AddCmd(u, WRITE_REG_CMD, CARD_OE, SD_OUTPUT_EN, 0);
    AddCmd(u, WRITE_REG_CMD, CARD_PWR_CTL, POWER_MASK, POWER_OFF);
    AddCmd(u, WRITE_REG_CMD, CARD_PWR_CTL, POWER_MASK | LDO3318_PWR_MASK, POWER_OFF | LDO_SUSPEND);
    r = SendCmd(u, MODE_C, 100);
    if (r == SD_OK) r = PullCtl(u, FALSE);
    return r;
}

static int SwitchClock(RTSX_USB *u, ULONG hz, UCHAR ssc, BOOLEAN initial)
{
    UCHAR n, mcu, div = CLK_DIV_1;
    ULONG clk;
    int r = WriteReg(u, SD_CFG1, SD_CLK_DIVIDE_MASK, (UCHAR)(initial ? SD_CLK_DIVIDE_128 : SD_CLK_DIVIDE_0));
    if (r != SD_OK) return r;
    clk = (initial ? 30000000UL : hz) / 1000000;
    if (!initial) clk *= 2;                             /* double clock mode */
    if (clk == u->CurClk) return SD_OK;
    if (clk <= 2 || clk - 2 > MAX_DIV_N) return SD_EIO;
    n = (UCHAR)(clk - 2);
    mcu = (UCHAR)(60 / clk + 3);
    if (mcu > 15) mcu = 15;
    while (n < MIN_DIV_N && div < CLK_DIV_4) {
        n = (UCHAR)((n + 2) * 2 - 2);
        div++;
    }
    if (ssc > 1) ssc--;                                 /* double clock */
    if (div > CLK_DIV_1) ssc = ssc > div - 1 ? (UCHAR)(ssc - (div - 1)) : SSC_DEPTH_2M;
    InitCmd(u);
    AddCmd(u, WRITE_REG_CMD, CLK_DIV, CLK_CHANGE, CLK_CHANGE);
    AddCmd(u, WRITE_REG_CMD, CLK_DIV, 0x3F, (UCHAR)((div << 4) | mcu));
    AddCmd(u, WRITE_REG_CMD, SSC_CTL1, SSC_RSTB, 0);
    AddCmd(u, WRITE_REG_CMD, SSC_CTL2, SSC_DEPTH_MASK, ssc);
    AddCmd(u, WRITE_REG_CMD, SSC_DIV_N_0, 0xFF, n);
    AddCmd(u, WRITE_REG_CMD, SSC_CTL1, SSC_RSTB, SSC_RSTB);
    r = SendCmd(u, MODE_C, 2000);
    if (r == SD_OK) r = WriteReg(u, SSC_CTL1, 0xFF, SSC_RSTB | SSC_8X_EN | SSC_SEL_4M);
    if (r != SD_OK) return r;
    RdcuClStall(500);
    r = WriteReg(u, CLK_DIV, CLK_CHANGE, 0);
    if (r == SD_OK) u->CurClk = clk;
    return r;
}

/* ------------------------------------------------------------------ */
/* SD host operations                                                  */
/* ------------------------------------------------------------------ */
static int HStatus(void *Ctx, BOOLEAN *Present, BOOLEAN *Wp)
{
    RTSX_USB *u = (RTSX_USB *)Ctx;
    USHORT st = 0;
    int r;
    if (u->Sync.Detached || u->Sync.Kept || u->Kept) return SD_ENODEV;
    r = CardStatus(u, &st);
    if (r != SD_OK) return r;
    *Present = (st & SD_CD) != 0;
    *Wp = (st & SD_WP) != 0;
    return SD_OK;
}

static int HSetIos(void *Ctx, BOOLEAN Power, ULONG Hz, int Width, BOOLEAN HighSpeed)
{
    RTSX_USB *u = (RTSX_USB *)Ctx;
    int r = SD_OK;
    /* a buffer kept by the layer below is not written again (rdcuclle.h) */
    if (u->Sync.Detached || u->Sync.Kept || u->Kept) return SD_ENODEV;
    if (!Power) {
        if (u->Power) r = RxPowerOff(u);
        u->Power = 0;
        u->CurClk = 0;
        return r;
    }
    if (!u->Power) {
        r = RxPowerOn(u);
        if (r != SD_OK) return r;
        u->Power = 1;
    }
    r = WriteReg(u, SD_CFG1, 0x03, (UCHAR)(Width == SD_WIDTH_4 ? SD_BUS_WIDTH_4BIT : SD_BUS_WIDTH_1BIT));
    if (r != SD_OK) return r;
    InitCmd(u);
    AddCmd(u, WRITE_REG_CMD, SD_CFG1, 0x0C, SD_20_MODE);
    AddCmd(u, WRITE_REG_CMD, CARD_CLK_SOURCE, 0xFF, CRC_FIX_CLK | SD30_VAR_CLK0 | SAMPLE_VAR_CLK1);
    if (HighSpeed) {
        AddCmd(u, WRITE_REG_CMD, SD_PUSH_POINT_CTL, SD20_TX_SEL_MASK, SD20_TX_14_AHEAD);
        AddCmd(u, WRITE_REG_CMD, SD_SAMPLE_POINT_CTL, SD20_RX_SEL_MASK, SD20_RX_14_DELAY);
    } else {
        AddCmd(u, WRITE_REG_CMD, SD_PUSH_POINT_CTL, 0xFF, 0);
        AddCmd(u, WRITE_REG_CMD, SD_SAMPLE_POINT_CTL, SD20_RX_SEL_MASK, SD20_RX_POS_EDGE);
    }
    r = SendCmd(u, MODE_C, 100);
    if (r != SD_OK) return r;
    return SwitchClock(u, Hz, SSC_DEPTH_512K, (BOOLEAN)(Hz <= 1000000));
}

static ULONG Be32(const UCHAR *p) { return ((ULONG)p[0] << 24) | ((ULONG)p[1] << 16) | ((ULONG)p[2] << 8) | p[3]; }

static int SendCmdGetRsp(RTSX_USB *u, SD_REQ *q)
{
    UCHAR type, *p;
    ULONG timeout = 100, stat = 0, len = 2, i;
    int r;
    switch (q->Rsp) {
    case SD_RSP_NONE: type = SD_RSP_TYPE_R0; break;
    case SD_RSP_R1B:  type = SD_RSP_TYPE_R1b; timeout = 3000; break;
    case SD_RSP_R2:   type = SD_RSP_TYPE_R2; break;
    case SD_RSP_R3:   type = SD_RSP_TYPE_R3; break;
    default:          type = SD_RSP_TYPE_R1; break;
    }
    InitCmd(u);
    AddCmd(u, WRITE_REG_CMD, SD_CMD0, 0xFF, (UCHAR)(0x40 | q->Cmd));
    AddCmd(u, WRITE_REG_CMD, SD_CMD1, 0xFF, (UCHAR)(q->Arg >> 24));
    AddCmd(u, WRITE_REG_CMD, SD_CMD2, 0xFF, (UCHAR)(q->Arg >> 16));
    AddCmd(u, WRITE_REG_CMD, SD_CMD3, 0xFF, (UCHAR)(q->Arg >> 8));
    AddCmd(u, WRITE_REG_CMD, SD_CMD4, 0xFF, (UCHAR)q->Arg);
    AddCmd(u, WRITE_REG_CMD, SD_CFG2, 0xFF, type);
    AddCmd(u, WRITE_REG_CMD, CARD_DATA_SOURCE, 0x01, PINGPONG_BUFFER);
    AddCmd(u, WRITE_REG_CMD, SD_TRANSFER, 0xFF, SD_TM_CMD_RSP | SD_TRANSFER_START);
    AddCmd(u, CHECK_REG_CMD, SD_TRANSFER, SD_TRANSFER_END | SD_STAT_IDLE, SD_TRANSFER_END | SD_STAT_IDLE);
    if (type == SD_RSP_TYPE_R2) {
        for (i = PPBUF_BASE2; i < PPBUF_BASE2 + 16; i++) AddCmd(u, READ_REG_CMD, (USHORT)i, 0, 0);
        stat = 16;
    } else if (type != SD_RSP_TYPE_R0) {
        for (i = SD_CMD0; i <= SD_CMD4; i++) AddCmd(u, READ_REG_CMD, (USHORT)i, 0, 0);
        stat = 5;
    }
    len += stat;
    AddCmd(u, READ_REG_CMD, SD_STAT1, 0, 0);
    r = SendCmd(u, MODE_CR, 100);
    if (r == SD_OK) r = GetRsp(u, len, timeout);
    if (r != SD_OK || (u->Rsp[0] & SD_TRANSFER_ERR)) {
        ClearError(u);
        return r != SD_OK ? r : SD_ETIMEOUT;
    }
    if (type == SD_RSP_TYPE_R0) return SD_OK;
    p = u->Rsp + 1;
    if ((p[0] & 0xC0) != 0) return SD_ECRC;
    if (type != SD_RSP_TYPE_R3 && (p[stat] & SD_CRC7_ERR)) return SD_ECRC;
    if (type == SD_RSP_TYPE_R2) {
        p[16] = 1;
        for (i = 0; i < 4; i++) q->Resp[i] = Be32(p + 1 + i * 4);
    } else {
        q->Resp[0] = Be32(p + 1);
    }
    return SD_OK;
}

/* single short block (CMD6 status, SCR) through the ping-pong buffer */
static int ReadShort(RTSX_USB *u, SD_REQ *q)
{
    ULONG cnt = q->BlkSize;
    int r;
    InitCmd(u);
    AddCmd(u, WRITE_REG_CMD, SD_CMD0, 0xFF, (UCHAR)(0x40 | q->Cmd));
    AddCmd(u, WRITE_REG_CMD, SD_CMD1, 0xFF, (UCHAR)(q->Arg >> 24));
    AddCmd(u, WRITE_REG_CMD, SD_CMD2, 0xFF, (UCHAR)(q->Arg >> 16));
    AddCmd(u, WRITE_REG_CMD, SD_CMD3, 0xFF, (UCHAR)(q->Arg >> 8));
    AddCmd(u, WRITE_REG_CMD, SD_CMD4, 0xFF, (UCHAR)q->Arg);
    AddCmd(u, WRITE_REG_CMD, SD_BYTE_CNT_L, 0xFF, (UCHAR)cnt);
    AddCmd(u, WRITE_REG_CMD, SD_BYTE_CNT_H, 0xFF, (UCHAR)(cnt >> 8));
    AddCmd(u, WRITE_REG_CMD, SD_BLOCK_CNT_L, 0xFF, 1);
    AddCmd(u, WRITE_REG_CMD, SD_BLOCK_CNT_H, 0xFF, 0);
    AddCmd(u, WRITE_REG_CMD, SD_CFG2, 0xFF, SD_RSP_LEN_6);
    AddCmd(u, WRITE_REG_CMD, CARD_DATA_SOURCE, 0x01, PINGPONG_BUFFER);
    AddCmd(u, WRITE_REG_CMD, SD_TRANSFER, 0xFF, SD_TM_NORMAL_READ | SD_TRANSFER_START);
    AddCmd(u, CHECK_REG_CMD, SD_TRANSFER, SD_TRANSFER_END, SD_TRANSFER_END);
    AddCmd(u, READ_REG_CMD, SD_CMD1, 0, 0);
    AddCmd(u, READ_REG_CMD, SD_CMD2, 0, 0);
    AddCmd(u, READ_REG_CMD, SD_CMD3, 0, 0);
    AddCmd(u, READ_REG_CMD, SD_CMD4, 0, 0);
    r = SendCmd(u, MODE_CR, 200);
    if (r == SD_OK) r = GetRsp(u, 5, 200);
    if (r != SD_OK || (u->Rsp[0] & SD_TRANSFER_ERR)) {
        ClearError(u);
        return r != SD_OK ? r : SD_EIO;
    }
    q->Resp[0] = Be32(u->Rsp + 1);
    return ReadPpbuf(u, q->Data, (USHORT)cnt);
}

/* 512 byte blocks through the ring buffer and the bulk pipes */
static int RwMulti(RTSX_USB *u, SD_REQ *q)
{
    ULONG len = q->Blocks * 512, got = 0;
    UCHAR cfg2, mode, flag;
    RDCUCL_STATUS x;
    int r;
    if (len > XFER_MAX) return SD_EIO;
    if (q->Write) {
        cfg2 = SD_NO_CALCULATE_CRC7 | SD_NO_CHECK_CRC7 | SD_RSP_LEN_0;
        mode = SD_TM_AUTO_WRITE_3;
        flag = MODE_CDOR;
        if (Held(u)) return SD_ENODEV;
        RdcuClUtCopy(u->Data, q->Data, len);
    } else {
        cfg2 = SD_RSP_LEN_0;
        mode = SD_TM_AUTO_READ_3;
        flag = MODE_CDIR;
    }
    InitCmd(u);
    AddCmd(u, WRITE_REG_CMD, SD_BYTE_CNT_L, 0xFF, 0x00);
    AddCmd(u, WRITE_REG_CMD, SD_BYTE_CNT_H, 0xFF, 0x02);
    AddCmd(u, WRITE_REG_CMD, SD_BLOCK_CNT_L, 0xFF, (UCHAR)q->Blocks);
    AddCmd(u, WRITE_REG_CMD, SD_BLOCK_CNT_H, 0xFF, (UCHAR)(q->Blocks >> 8));
    AddCmd(u, WRITE_REG_CMD, CARD_DATA_SOURCE, 0x01, RING_BUFFER);
    AddCmd(u, WRITE_REG_CMD, MC_DMA_TC3, 0xFF, (UCHAR)(len >> 24));
    AddCmd(u, WRITE_REG_CMD, MC_DMA_TC2, 0xFF, (UCHAR)(len >> 16));
    AddCmd(u, WRITE_REG_CMD, MC_DMA_TC1, 0xFF, (UCHAR)(len >> 8));
    AddCmd(u, WRITE_REG_CMD, MC_DMA_TC0, 0xFF, (UCHAR)len);
    AddCmd(u, WRITE_REG_CMD, MC_DMA_CTL, 0x03 | DMA_PACK_SIZE_MASK,
           (UCHAR)((q->Write ? DMA_DIR_TO_CARD : DMA_DIR_FROM_CARD) | DMA_EN | DMA_512));
    AddCmd(u, WRITE_REG_CMD, SD_CFG2, 0xFF, cfg2);
    AddCmd(u, WRITE_REG_CMD, SD_TRANSFER, 0xFF, (UCHAR)(mode | SD_TRANSFER_START));
    AddCmd(u, CHECK_REG_CMD, SD_TRANSFER, SD_TRANSFER_END, SD_TRANSFER_END);
    r = SendCmd(u, flag, 100);
    if (r != SD_OK) return r;
    x = RdcuClSyncTransfer(&u->Sync, q->Write ? u->Out : u->In, u->Data, len, q->Write ? 0 : RDCUCL_XF_SHORT_OK,
                           10000, &got);
    if (x != RDCUCL_OK || got != len) {
        ClearError(u);
        return x != RDCUCL_OK ? Err(u, x) : SD_EIO;
    }
    r = GetRsp(u, 1, 2000);
    if (r != SD_OK) return r;
    if (u->Rsp[0] & SD_TRANSFER_ERR) {
        ClearError(u);
        return SD_EIO;
    }
    if (!q->Write) RdcuClUtCopy(q->Data, u->Data, len);
    return SD_OK;
}

static int HRequest(void *Ctx, SD_REQ *q)
{
    RTSX_USB *u = (RTSX_USB *)Ctx;
    USHORT cs = 0;
    int r;
    if (u->Sync.Detached || u->Sync.Kept || u->Kept) return SD_ENODEV;
    /* the card in the slot first, as WINUSB 1.4-pre's PCI reader reads it
       (rtsxpci.c, HRequest): a card pulled during a transfer is answered
       SD_ENOMEDIUM at the next request, which ends sdcard.c's tries (design
       record 0022, section 11, risk 4; roadmap question 997) */
    r = CardStatus(u, &cs);
    if (r != SD_OK) return r;
    if (!(cs & SD_CD)) return SD_ENOMEDIUM;
    if (q->Data == NULL) return SendCmdGetRsp(u, q);
    if (q->BlkSize != 512 && !q->Write) {
        /* the controller needs the full clock for data even in identification mode */
        return ReadShort(u, q);
    }
    r = SendCmdGetRsp(u, q);
    if (r != SD_OK) return r;
    r = RwMulti(u, q);
    /* the reader gone, or a transfer kept: no stop is built in the buffers */
    if (r == SD_ENODEV || u->Sync.Kept || u->Kept) return r == SD_OK ? SD_ENODEV : r;
    if (q->Stop) {
        SD_REQ s;
        RdcuClUtSet(&s, 0, sizeof(s));
        s.Cmd = 12;
        s.Rsp = SD_RSP_R1B;
        if (SendCmdGetRsp(u, &s) == SD_ENODEV) return SD_ENODEV;
        WriteReg(u, MC_FIFO_CTL, FIFO_FLUSH, FIFO_FLUSH);
    }
    return r;
}

static const SD_HOST_OPS RtsxUsbOps = { HStatus, HSetIos, HRequest };

/* ------------------------------------------------------------------ */
/* The reader's interface at its alternate in the configuration, and its
   bulk pair, the first IN and the first OUT before the next interface */
static const UCHAR *RtsxFindIf(const RDCUCL_DEV_INFO *Info, ULONG Ifn, ULONG Alt, const UCHAR **EpOut,
                               const UCHAR **EpIn)
{
    const UCHAR *End = Info->Config + Info->ConfigLength;
    const UCHAR *If = NULL, *d, *epOut = NULL, *epIn = NULL;

    *EpOut = NULL;
    *EpIn = NULL;
    if (Info->Config == NULL || Info->ConfigLength < 9 || Info->Config[0] < 2 || Info->Config[0] > Info->ConfigLength) {
        return NULL;
    }
    for (d = Info->Config; d != NULL; d = RdcuClUtNextDesc(d, End)) {
        if (d[0] >= 9 && d[1] == RTSX_DT_INTERFACE && d[2] == Ifn && d[3] == Alt) {
            If = d;
            break;
        }
    }
    if (If == NULL) {
        return NULL;
    }
    d = If;
    while ((d = RdcuClUtNextDesc(d, End)) != NULL && d[1] != RTSX_DT_INTERFACE) {
        if (d[1] == RTSX_DT_ENDPOINT && d[0] >= 7 && (d[3] & 3) == RTSX_EP_BULK) {
            if (d[2] & 0x80) { if (!epIn) epIn = d; }
            else if (!epOut) epOut = d;
        }
    }
    *EpOut = epOut;
    *EpIn = epIn;
    return If;
}

/* One of the bulk pair opened, a transfer of the bounce buffer at most */
static RDCUCL_STATUS RtsxOpen(RTSX_USB *u, const UCHAR *Ep, RDCUCL_PIPE **Pipe)
{
    RDCUCL_PIPE_CAPS caps;

    caps.Transfers = 1;
    caps.MaxLength = XFER_MAX;
    caps.MaxPackets = 0;
    caps.Interval = 0;
    return RdcuClPipeOpen(u->Dev, Ep, &caps, Pipe);
}

/* The bulk pair closed, each transfer on it ended first (rdcuclle.h); a
   transfer the layer below keeps keeps the reader's memory for the run */
static void RtsxClose(RTSX_USB *u)
{
    if (u->Out != NULL) {
        if (RdcuClPipeClose(u->Out) == RDCUCL_E_KEPT) u->Kept = 1;
        u->Out = NULL;
    }
    if (u->In != NULL) {
        if (RdcuClPipeClose(u->In) == RDCUCL_E_KEPT) u->Kept = 1;
        u->In = NULL;
    }
}

/* The first character of the device's serial number, the part of the
   card's identity WINUSB 1.4-pre took from it (Dev->Serial[0]), or 0 */
static ULONG RtsxSerial0(RTSX_USB *u, const UCHAR *Dd)
{
    UCHAR setup[8], buf[4];
    ULONG got = 0;

    if (Dd[16] == 0) {
        return 0;
    }
    setup[0] = 0x80;                /* device to host, standard, device */
    setup[1] = 6;                   /* GET_DESCRIPTOR */
    RdcuClUtPut16(setup + 2, (USHORT)((RTSX_DT_STRING << 8) | Dd[16]));
    RdcuClUtPut16(setup + 4, 0x0409);
    RdcuClUtPut16(setup + 6, (USHORT)sizeof(buf));
    if (RdcuClDevControl(u->Dev, setup, buf, sizeof(buf), 1000, &got) != RDCUCL_OK || got < 4) {
        return 0;
    }
    return buf[2];
}

/* The class table's attach (rdcuclen.h) */
static RDCUCL_STATUS RtsxUsbAttach(RDCUCL_HOST *Host, RDCUCL_DEV *Dev, ULONG Ifn, RDCUCL_INST **Inst)
{
    RDCUCL_DEV_INFO info;
    USHORT vid, pid;
    const UCHAR *If, *epOut = NULL, *epIn = NULL;
    RTSX_USB *u;
    RDCUCL_STATUS st = RDCUCL_E_IO;

    *Inst = NULL;
    if (RdcuClDevInfo(Dev, &info) != RDCUCL_OK || (If = RtsxFindIf(&info, Ifn, 0, &epOut, &epIn)) == NULL) {
        return RDCUCL_E_PARAM;
    }
    vid = RdcuClUtGet16(info.Device + 8);
    pid = RdcuClUtGet16(info.Device + 10);
    if (vid != 0x0BDA || (pid != 0x0129 && pid != 0x0139 && pid != 0x0140)) return RDCUCL_E_PARAM;
    if (!epIn || !epOut) return RDCUCL_E_PARAM;
    u = (RTSX_USB *)RdcuClMemAlloc(sizeof(RTSX_USB));
    if (u == NULL) return RDCUCL_E_NOMEM;
    u->Host = Host;
    u->Dev = Dev;
    u->Iface = If[2]; u->Alt = If[3];
    u->Vendor = vid;
    u->Product = pid;
    RdcuClSyncInit(&u->Sync, Host, XFER_MAX);
    u->Cmd = (UCHAR *)RdcuClMemAlloc(IOBUF_SIZE);
    u->Rsp = (UCHAR *)RdcuClMemAlloc(IOBUF_SIZE);
    u->Data = (UCHAR *)RdcuClMemAlloc(XFER_MAX);
    if (!u->Cmd || !u->Rsp || !u->Data || RtsxOpen(u, epOut, &u->Out) != RDCUCL_OK ||
        RtsxOpen(u, epIn, &u->In) != RDCUCL_OK) {
        goto fail;
    }
    if (InitChip(u) != SD_OK) {
        RdcuClUtLog(RDCUCL_UT_ERR, "rtsx %04x:%04x: Realtek card reader does not answer\n", (ULONG)vid, (ULONG)pid);
        goto fail;
    }
    RdcuClUtFormat(u->Name, sizeof(u->Name), "Realtek RTS51%02u", (ULONG)(pid == 0x0129 ? 29 : pid == 0x0139 ? 39 : 79));
    RdcuClUtLog(RDCUCL_UT_INFO, "rtsx %04x:%04x: %s card reader (%s package)\n", (ULONG)vid, (ULONG)pid, u->Name,
           u->Package == LQFP48 ? "LQFP48" : "QFN24");
    u->Card = SdAttach(Host, u->Name, ((ULONG)pid << 12) ^ (RtsxSerial0(u, info.Device) << 20) ^ 0x0BDA,
                       XFER_MAX / 512, 50000000, &RtsxUsbOps, u);
    if (u->Card == NULL) {
        st = RDCUCL_E_NOMEM;            /* no card, or no unit for it: the interface not kept */
        goto fail;
    }
    /* the detach begun, or a transfer kept, during the card's set-up: the
       attach fails (rdcuclen.h), the card's unit shown leaving again */
    if (u->Sync.Detached || u->Sync.Kept) {
        SdDetach(u->Card);
        u->Card = NULL;
        st = u->Sync.Kept ? RDCUCL_E_FAILED : RDCUCL_E_GONE;
        goto fail;
    }
    *Inst = u;
    return RDCUCL_OK;
fail:
    RtsxClose(u);
    if (u->Kept || u->Sync.Kept) {
        return st;                  /* the memory is the layer below's for the run */
    }
    RdcuClMemFree(u->Cmd);
    RdcuClMemFree(u->Rsp);
    RdcuClMemFree(u->Data);
    RdcuClMemFree(u);
    return st;
}

/* The class table's detach: the card's unit shown leaving, the pipes
   closed, the memory freed unless a transfer of it is kept */
static void RtsxUsbDetach(RDCUCL_INST *u)
{
    SdDetach(u->Card);
    u->Card = NULL;
    RtsxClose(u);
    if (u->Kept || u->Sync.Kept) {
        return;
    }
    RdcuClMemFree(u->Cmd);
    RdcuClMemFree(u->Rsp);
    RdcuClMemFree(u->Data);
    RdcuClMemFree(u);
}

/* The class table's work: the card's (rdcusdcd.c, SdWork) */
static ULONG RtsxUsbService(RDCUCL_INST *u, ULONG *NotBefore)
{
    RDCUCL_TOKEN tok = RdcuClLock(u->Host);
    UCHAR reinit = u->Reinit;
    ULONG gen = u->ReinitGen;
    BOOLEAN current;
    int r;

    u->Reinit = 0;
    RdcuClUnlock(u->Host, tok);
    if (reinit) {
        /* after a reset, with the gate lifted: the chip set up again, the
           card powered down, then set up again; the card's requests are
           answered not ready until here (SdScsi, Resetting) */
        u->Power = 0;
        u->CurClk = 0;
        /* USB reset does not promise that the removable card lost power. */
        r = (InitChip(u) != SD_OK || RxPowerOff(u) != SD_OK) ? SD_EIO : SdRestoreReset(u->Card);
        /* told to the card only for the reset still current: a reset begun
           meanwhile (a peer's, beside this work; rdcuclen.h) has marked the
           card resetting again, and its own end asks for its own set-up */
        tok = RdcuClLock(u->Host);
        current = (BOOLEAN)(gen == u->ResetGen && !u->Resetting);
        if (current) {
            /* under the lock, so that no reset begins between the check and
               the card's end (SdEndReset sets flags, moves the target's
               generation and wakes the work, none of which waits) */
            SdEndReset(u->Card, r == SD_OK ? SD_OK : SD_EIO);
        }
        RdcuClUnlock(u->Host, tok);
    }
    return SdWork(u->Card, NotBefore);
}

/* A device reset (rdcuclen.h), its three steps */
static void RtsxUsbBeginDeviceReset(RDCUCL_INST *u)
{
    RDCUCL_TOKEN tok;

    /* All card requests are synchronous and serialized by the USB worker. */
    tok = RdcuClLock(u->Host);
    u->Resetting = 1;
    u->Reinit = 0;
    u->ResetGen++;
    RdcuClUnlock(u->Host, tok);
    SdBeginReset(u->Card);
    RtsxClose(u);
}

static RDCUCL_STATUS RtsxUsbRestoreDevice(RDCUCL_INST *u)
{
    RDCUCL_DEV_INFO info;
    const UCHAR *epOut = NULL, *epIn = NULL;
    RDCUCL_STATUS r;

    if (u->Kept || u->Sync.Kept) return RDCUCL_E_KEPT;
    if (u->Sync.Detached || !u->Resetting) return RDCUCL_E_GONE;
    if (RdcuClDevInfo(u->Dev, &info) != RDCUCL_OK || RtsxFindIf(&info, u->Iface, u->Alt, &epOut, &epIn) == NULL ||
        !epOut || !epIn) return RDCUCL_E_GONE;
    if (u->Alt && RdcuClIfSelect(u->Dev, u->Iface, u->Alt) != RDCUCL_OK) return RDCUCL_E_IO;
    r = RtsxOpen(u, epOut, &u->Out);
    if (r == RDCUCL_OK) r = RtsxOpen(u, epIn, &u->In);
    /* the reset's gate refuses every transfer until its end (rdcuclle.h,
       RdcuClDevReset, step 2): the chip and the card are set up again by
       the work once it has ended */
    return r;
}

static void RtsxUsbEndDeviceReset(RDCUCL_INST *u, RDCUCL_STATUS Result)
{
    RDCUCL_TOKEN tok;

    if (Result != RDCUCL_OK) {
        RtsxClose(u);
        SdEndReset(u->Card, SD_EIO);
        return;
    }
    tok = RdcuClLock(u->Host);
    u->Resetting = 0;
    u->Reinit = 1;
    u->ReinitGen = u->ResetGen;
    RdcuClWakeWork(u->Host);
    RdcuClUnlock(u->Host, tok);
}

/* the class table (rdcuclen.h): the vendor specific interface of the Realtek USB2.0-CRW card
   readers, by their ids, as WINUSB 1.4-pre's RtsxMatch read the interface's class */
static const RDCUCL_MATCH RtsxMatch[3] = {
    { RDCUCL_MATCH_CLASS | RDCUCL_MATCH_VENDOR | RDCUCL_MATCH_PRODUCT, 0xFF, 0, 0, 0, 0x0BDA, 0x0129 },
    { RDCUCL_MATCH_CLASS | RDCUCL_MATCH_VENDOR | RDCUCL_MATCH_PRODUCT, 0xFF, 0, 0, 0, 0x0BDA, 0x0139 },
    { RDCUCL_MATCH_CLASS | RDCUCL_MATCH_VENDOR | RDCUCL_MATCH_PRODUCT, 0xFF, 0, 0, 0, 0x0BDA, 0x0140 }
};

const RDCUCL_CLASS RdcuRtsxClass = {
    RDCUCL_CONTRACT_VERSION, "card reader", RtsxMatch, 3, NULL, 0,
    RtsxUsbAttach, RtsxUsbDetach, RtsxUsbService, NULL,
    RtsxUsbBeginDeviceReset, RtsxUsbRestoreDevice, RtsxUsbEndDeviceReset, NULL, NULL
};
