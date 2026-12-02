/*
 * rdcubrn.c - the SPTI writer program of the class guest rig's optical case
 * (tests/guests/winwdm/README.md, case uasburn; record 0083, section 7).
 * Test code only. A Win32 console program for Windows 2000, XP and 7 (32-bit),
 * built with MSVC 6.0 (build-rdcubrn.cmd). The SPTI layout and control codes
 * are those of ntddscsi.h and ntddstor.h (x86). Every line goes to standard
 * output, which the guest's leg sends to COM1; each line starts "BR ".
 *
 * The writer is the drive letter whose STORAGE_DEVICE_DESCRIPTOR names
 * vendor QEMU and product MMC Writer. Before any step the program prints the
 * letter, IOCTL_SCSI_GET_ADDRESS, IOCTL_SCSI_GET_CAPABILITIES, the
 * StorageAdapterProperty transfer limits and IOCTL_SCSI_GET_INQUIRY_DATA of
 * \\.\SCSIn: (port-match counts the writer found there by address).
 *
 *   rdcubrn binding            report the model writer's optical service
 *   rdcubrn letter FILE         the writer's letter written to FILE ("E:")
 *   rdcubrn hash FILE...        SHA-256 of each file (the program's own code;
 *                               Windows 2000 has no CryptoAPI SHA-256)
 *   rdcubrn spti-selftest       returned packet and sense fixtures
 *   rdcubrn sha-selftest        that SHA-256 on the FIPS 180-2 vectors
 *   rdcubrn probe               GET CONFIGURATION, READ DISC INFORMATION
 *   rdcubrn blank IMMED SEC TYPE  BLANK (TYPE 0 full, 1 minimal), then probe
 *   rdcubrn write MIB           MODE SELECT page 05h (TAO, mode 1), READ TRACK
 *                               INFORMATION, WRITE(10) of MIB MiB at the NWA
 *   rdcubrn flush IMMED SEC     SYNCHRONIZE CACHE
 *   rdcubrn close IMMED SEC     CLOSE TRACK, then CLOSE SESSION
 *   rdcubrn verify MIB LBA      READ(10) and compare with the write pattern
 *   rdcubrn close-test 0 SEC    write 1 MiB, close (non-IMMED), verify
 *   rdcubrn close-buffered 0 SEC  the same with the two closes sent by
 *                               IOCTL_SCSI_PASS_THROUGH (buffered) instead
 *   rdcubrn flush-test 0 SEC    write 1 MiB, flush, close, verify
 *   rdcubrn immed 1 SEC         BLANK, write, flush, close, all IMMED with
 *                               TEST UNIT READY and REQUEST SENSE polling
 *   rdcubrn cancel S SEC        write 1 MiB, CLOSE TRACK, cancel after S s
 *   rdcubrn unplug 0 SEC        write 1 MiB, "E0 WANT cut uas", CLOSE TRACK
 *   rdcubrn sibling-ready [MS]  probe the writer's LUN 1 volume, or report
 *                               the matching unlettered disk for DiskPart
 *   rdcubrn sibling 0 SEC       write 1 MiB, CLOSE TRACK while a second
 *                               thread writes and reads the verified LUN 1
 *                               volume,
 *                               close session, verify
 *   rdcubrn sibling-blank 0 SEC
 *                               minimal synchronous BLANK with the same
 *                               LUN 1 thread, then probe the empty disc
 *
 * SEC is the caller's SPTI TimeOutValue for the long command. Each command
 * prints one line: name, opcode, timeout, start tick, elapsed ms, the
 * DeviceIoControl result and Win32 error, the SCSI status, sense key/ASC/ASCQ
 * and progress, and which pass-through form carried it (spti=direct or
 * buffered). SPTI returns no SRB status (srb=unavailable). CLOSE TRACK names
 * the track READ TRACK INFORMATION reported. Polls print
 * "BR poll sense=KK/AA/QQ progress=N". The last line is "BR PASS" or
 * "BR FAIL"; the exit code is 0 only with PASS.
 *
 * Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
 */
#define _WIN32_WINNT 0x0400
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <winioctl.h>
#include <errno.h>
#include <process.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define SPT_BUFFERED 0x4d004
#define SPT_DIRECT 0x4d014
#define GET_ADDRESS 0x41018
#define GET_CAPS 0x41010
#define GET_INQUIRY 0x4100c
#define QUERY_PROPERTY 0x2d1400
#define BLOCK 2048
#define MAX_DATA (2 * 1024 * 1024)
#define DATA_IN 1
#define DATA_OUT 0
#define NONE 2
#define UNPLUG_WAIT ((DWORD)-1)
#define UNPLUG_WAIT_MS 60000
#define CANCEL_HANDBACK_MS 30000
#define SIBLING_WAIT_MS 300000

typedef struct {
    USHORT length;
    UCHAR scsi, path, target, lun, cdb_len, sense_len, direction;
    ULONG bytes, timeout;
    void *buffer;
    ULONG sense_offset;
    UCHAR cdb[16];
    UCHAR sense[32];
} Packet;

typedef char PacketLayout[(FIELD_OFFSET(Packet, sense) == 44 &&
                           FIELD_OFFSET(Packet, buffer) == 20) ? 1 : -1];

typedef struct {
    ULONG length;
    UCHAR port, path, target, lun;
} Address;

typedef BOOL (WINAPI *CancelThreadIo)(HANDLE);

static HANDLE writer, event;
static CancelThreadIo cancel_sync;
static Address address;
static DWORD max_bytes, max_pages, alignment, error, last_ms;
static unsigned sk, asc, ascq, progress;
static BYTE *data;
static char root[] = "X:\\";
static HANDLE sibling_stop;
static char sibling_letter;
static DWORD sibling_count, track_no, last_bytes;
static int buffered, deferred;

static DWORD be32(const BYTE *p)
{
    return ((DWORD)p[0] << 24) | ((DWORD)p[1] << 16) | ((DWORD)p[2] << 8) | p[3];
}

static void put32(BYTE *p, DWORD n)
{
    p[0] = (BYTE)(n >> 24);
    p[1] = (BYTE)(n >> 16);
    p[2] = (BYTE)(n >> 8);
    p[3] = (BYTE)n;
}

static DWORD le32(const BYTE *p)
{
    DWORD value;
    memcpy(&value, p, sizeof(value));
    return value;
}

static HANDLE open_letter(char letter, DWORD flags)
{
    char path[] = "\\\\.\\X:";
    path[4] = letter;
    return CreateFileA(path, GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE,
                       NULL, OPEN_EXISTING, flags, NULL);
}

static DWORD query(HANDLE h, DWORD code, ULONG property, void *buf, DWORD bytes)
{
    ULONG in[3] = {0, 0, 0};
    DWORD got = 0;
    BOOL ok;
    ZeroMemory(buf, bytes);
    in[0] = property;
    ok = DeviceIoControl(h, code, code == QUERY_PROPERTY ? in : NULL,
                         code == QUERY_PROPERTY ? sizeof(in) : 0, buf, bytes, &got, NULL);
    if (!ok) {
        printf("BR query=0x%lx property=%lu error=%lu\n", code, property, GetLastError());
        return 0;
    }
    return got;
}

static int identity(const BYTE *b, DWORD got, DWORD field, const char *value)
{
    DWORD offset;
    size_t n = strlen(value);
    if (got < field + 4) return 0;
    offset = le32(b + field);
    if (!offset || offset >= got || n >= got - offset) return 0;
    return !memcmp(b + offset, value, n) && (b[offset + n] == 0 || b[offset + n] == ' ');
}

static void port_inquiry(void)
{
    static BYTE b[65536];
    char port[32];
    DWORD got, n, pos, i, bytes, next, matches = 0;
    HANDLE h;
    sprintf(port, "\\\\.\\SCSI%u:", (unsigned)address.port);
    h = CreateFileA(port, GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE,
                    NULL, OPEN_EXISTING, 0, NULL);
    if (h == INVALID_HANDLE_VALUE) {
        printf("BR inquiry port=%u error=%lu\n", (unsigned)address.port, GetLastError());
        printf("BR port-match=0 buses=0 bytes=0\n");
        return;
    }
    got = query(h, GET_INQUIRY, 0, b, sizeof(b));
    CloseHandle(h);
    n = got >= 4 ? b[0] : 0;
    for (i = 0; i < n && 12 + i * 8 <= got; ++i) {
        pos = le32(b + 8 + i * 8);
        while (pos && pos <= got - 12) {
            bytes = le32(b + pos + 4);
            next = le32(b + pos + 8);
            if (bytes > got - pos - 12) break;
            if (bytes >= 36) {
                printf("BR inquiry path=%u target=%u lun=%u claimed=%u pdt=%02x vendor=%.8s product=%.16s\n",
                       b[pos], b[pos + 1], b[pos + 2], b[pos + 3], b[pos + 12] & 31,
                       b + pos + 20, b + pos + 28);
                if (b[pos] == address.path && b[pos + 1] == address.target &&
                    b[pos + 2] == address.lun && (b[pos + 12] & 31) == 5 &&
                    !memcmp(b + pos + 20, "QEMU    MMC Writer", 18)) ++matches;
            }
            if (next <= pos) break;
            pos = next;
        }
    }
    printf("BR port-match=%lu buses=%lu bytes=%lu\n", matches, n, got);
}

static int find_writer(int wait)
{
    BYTE b[2048];
    DWORD until = GetTickCount() + 180000, got, caps_max = 0, caps_pages = 0, caps_mask = 0;
    HANDLE h;
    char letter;
    SetErrorMode(SEM_FAILCRITICALERRORS | SEM_NOOPENFILEERRORBOX);
    do {
        for (letter = 'D'; letter <= 'Z'; ++letter) {
            root[0] = letter;
            if (GetDriveTypeA(root) != DRIVE_CDROM) continue;
            h = open_letter(letter, 0);
            if (h == INVALID_HANDLE_VALUE) continue;
            got = query(h, QUERY_PROPERTY, 0, b, sizeof(b));
            if (!identity(b, got, 12, "QEMU") || !identity(b, got, 16, "MMC Writer")) {
                CloseHandle(h);
                continue;
            }
            printf("BR drive=%c: vendor=QEMU product=MMC Writer\n", letter);
            got = query(h, GET_ADDRESS, 0, &address, sizeof(address));
            if (got < sizeof(address)) {
                CloseHandle(h);
                return 0;
            }
            printf("BR address port=%u path=%u target=%u lun=%u\n",
                   address.port, address.path, address.target, address.lun);
            if (query(h, GET_CAPS, 0, b, sizeof(b)) >= 20) {
                caps_max = le32(b + 4);
                caps_pages = le32(b + 8);
                caps_mask = le32(b + 16);
            }
            printf("BR capabilities max=%lu alignment=0x%lx pages=%lu\n", caps_max, caps_mask, caps_pages);
            if (query(h, QUERY_PROPERTY, 1, b, sizeof(b)) >= 20) {
                max_bytes = le32(b + 8);
                max_pages = le32(b + 12);
                alignment = le32(b + 16);
            }
            printf("BR adapter max=%lu alignment=0x%lx pages=%lu\n", max_bytes, alignment, max_pages);
            CloseHandle(h);
            port_inquiry();
            if (!max_bytes || (caps_max && caps_max < max_bytes)) max_bytes = caps_max;
            if (!max_pages || (caps_pages && caps_pages < max_pages)) max_pages = caps_pages;
            alignment |= caps_mask;
            return address.lun == 0 && max_bytes >= BLOCK && alignment < MAX_DATA &&
                   !(alignment & (alignment + 1));
        }
        if (!wait) break;
        Sleep(2000);
    } while ((LONG)(GetTickCount() - until) < 0);
    return 0;
}

static int decode(const BYTE *sense, unsigned n)
{
    unsigned i, code;
    sk = asc = ascq = progress = 0;
    deferred = 0;
    if (n < 8) return 0;
    code = sense[0] & 0x7f;
    if (n > 8U + sense[7]) n = 8U + sense[7];
    deferred = code == 0x71 || code == 0x73;
    switch (code) {
    case 0x70:
    case 0x71:
        sk = sense[2] & 15;
        if (n >= 14) {
            asc = sense[12]; ascq = sense[13];
        }
        if (n >= 18 && (sense[15] & 0x80)) progress = sense[16] * 256U + sense[17];
        break;
    case 0x72:
    case 0x73:
        sk = sense[1] & 15;
        asc = sense[2]; ascq = sense[3];
        for (i = 8; i + 2 <= n && i + 2 + sense[i + 1] <= n; i += 2 + sense[i + 1]) {
            if (sense[i] == 0x0a && sense[i + 1] >= 6)
                progress = sense[i + 6] * 256U + sense[i + 7];
        }
        break;
    default:
        return 0;
    }
    return !deferred;
}

static int packet_reply(const Packet *p, DWORD got, DWORD requested)
{
    DWORD header = FIELD_OFFSET(Packet, sense), n;
    sk = asc = ascq = progress = 0;
    deferred = 0;
    last_bytes = 0;
    if (got < header || got > sizeof(*p) || p->length != header || p->bytes > requested)
        return 0;
    last_bytes = p->bytes;
    if (p->scsi == 2 && p->sense_offset == header) {
        n = got - header;
        if (n > p->sense_len) n = p->sense_len;
        decode(p->sense, (unsigned)n);
    }
    return 1;
}

static DWORD chunk_blocks(DWORD bytes, DWORD pages, DWORD page_size, DWORD offset)
{
    if (bytes > MAX_DATA) bytes = MAX_DATA;
    /* Avoid multiplying the page count unless its span limits this buffer. */
    if (pages && pages <= (bytes + offset - 1) / page_size)
        bytes = pages * page_size - offset;
    return bytes / BLOCK;
}

static int spti_selftest(void)
{
    Packet p;
    DWORD header = FIELD_OFFSET(Packet, sense);
    ZeroMemory(&p, sizeof(p));
    p.length = (USHORT)header;
    if (packet_reply(&p, header - 1, 0) || !packet_reply(&p, header, 0)) return 0;
    p.bytes = 9;
    if (packet_reply(&p, header, 8) || !packet_reply(&p, header, 18) || last_bytes != 9) return 0;
    p.scsi = 2;
    p.sense_offset = header;
    p.sense_len = sizeof(p.sense);
    p.sense[0] = 0x70; p.sense[2] = 2; p.sense[7] = 10;
    p.sense[12] = 4; p.sense[13] = 7; p.sense[15] = 0x80; p.sense[16] = 1;
    if (!packet_reply(&p, header + 7, 18) || sk || progress) return 0;
    if (!packet_reply(&p, header + 13, 18) || asc || ascq || progress) return 0;
    if (!packet_reply(&p, header + 18, 18) || sk != 2 || ascq != 7 || progress != 256) return 0;
    p.sense_len = 13;
    if (!packet_reply(&p, header + 18, 18) || ascq || progress) return 0;
    p.sense[7] = 5;
    if (!decode(p.sense, 18) || ascq || progress || decode(p.sense, 0)) return 0;
    p.sense[0] = 0x71;
    if (decode(p.sense, 18) || !deferred) return 0;
    p.sense[0] = 0x73;
    if (decode(p.sense, 8) || !deferred) return 0;
    return chunk_blocks(65536, 2, 4096, 0) == 4 &&
           chunk_blocks(65536, 2, 4096, 2048) == 3 &&
           chunk_blocks(65536, 1, 4096, 4095) == 0 &&
           chunk_blocks(4096, 16, 4096, 0) == 2 &&
           chunk_blocks(4096, 0, 4096, 0) == 2 &&
           chunk_blocks(MAX_DATA * 2, (DWORD)-1, 4096, 0) == MAX_DATA / BLOCK;
}

static void no_handback(const char *name)
{
    /* The IRP can still own these buffers. Leave them live for teardown. */
    printf("BR handback-timeout cmd=%s\nBR FAIL\n", name);
    ExitProcess(1);
}

static DWORD command_wait(HANDLE handle, const char *name, const char *stage, DWORD ms)
{
    DWORD start = GetTickCount(), result, wait_error;
    printf("BR io-wait-start cmd=%s stage=%s tick=%lu timeout_ms=%lu\n", name, stage, start, ms);
    result = WaitForSingleObject(handle, ms);
    wait_error = result == WAIT_FAILED ? GetLastError() : 0;
    printf("BR io-wait cmd=%s stage=%s result=%lu error=%lu ms=%lu\n",
           name, stage, result, wait_error, GetTickCount() - start);
    return result;
}

typedef struct {
    Packet *packet;
    const char *name;
    HANDLE entered;
    DWORD code, entry, end, got, error;
    BOOL ok;
} SyncRequest;

static unsigned __stdcall sync_ioctl(void *arg)
{
    SyncRequest *io = arg;
    Packet *p = io->packet;
    io->entry = GetTickCount();
    printf("BR io-entry cmd=%s tick=%lu\n", io->name, io->entry);
    SetEvent(io->entered);
    io->ok = DeviceIoControl(writer, io->code, p, sizeof(*p), p, sizeof(*p), &io->got, NULL);
    io->error = io->ok ? 0 : GetLastError();
    io->end = GetTickCount();
    printf("BR io-return cmd=%s tick=%lu ok=%u error=%lu\n",
           io->name, io->end, (unsigned)!!io->ok, io->error);
    return 0;
}

static int sync_cancel_command(SyncRequest *io, DWORD delay, BOOL *called,
                               BOOL *cancel_ok, DWORD *completion_ms)
{
    HANDLE worker = NULL;
    unsigned thread_id;
    DWORD elapsed, budget, signaled, at, result_tick, cancel_error;
    io->entered = CreateEvent(NULL, TRUE, FALSE, NULL);
    if (io->entered)
        worker = (HANDLE)_beginthreadex(NULL, 0, sync_ioctl, io, 0, &thread_id);
    if (!worker) {
        error = io->entered ? (DWORD)errno : GetLastError();
        if (io->entered) CloseHandle(io->entered);
        printf("BR cancel-rig cmd=%s setup_error=%lu\n", io->name, error);
        return 0;
    }

    /* Wait from IOCTL entry. The only I/O in flight on this worker at the
     * deadline is the synchronous CLOSE on the optical class handle. */
    if (command_wait(io->entered, io->name, "entry", delay) != WAIT_OBJECT_0)
        no_handback(io->name);
    elapsed = GetTickCount() - io->entry;
    budget = elapsed < delay ? delay - elapsed : 0;
    signaled = command_wait(worker, io->name, "before-cancel", budget);
    if (signaled == WAIT_TIMEOUT) {
        *called = TRUE;
        at = GetTickCount();
        printf("BR cancel-entry cmd=%s api=CancelSynchronousIo tick=%lu\n", io->name, at);
        *cancel_ok = cancel_sync(worker);
        cancel_error = *cancel_ok ? 0 : GetLastError();
        result_tick = GetTickCount();
        printf("BR cancel-return cmd=%s api=CancelSynchronousIo tick=%lu ok=%u error=%lu\n",
               io->name, result_tick, (unsigned)!!*cancel_ok, cancel_error);
        elapsed = GetTickCount() - at;
        /* A late cancel API return can race the worker's exit after GOOD. */
        budget = elapsed < CANCEL_HANDBACK_MS ? CANCEL_HANDBACK_MS - elapsed : CANCEL_HANDBACK_MS;
        signaled = command_wait(worker, io->name, "handback", budget);
        if (signaled != WAIT_OBJECT_0) no_handback(io->name);
        *completion_ms = io->end - at;
        if (result_tick - at >= CANCEL_HANDBACK_MS) *cancel_ok = FALSE;
    }
    if (signaled != WAIT_OBJECT_0) no_handback(io->name);
    CloseHandle(worker);
    CloseHandle(io->entered);
    return 1;
}

/* wait is zero for synchronous I/O, UNPLUG_WAIT for removal, or seconds until cancellation. */
static int command(const char *name, const BYTE *cdb, UCHAR len, UCHAR direction,
                   DWORD bytes, DWORD timeout, DWORD wait)
{
    Packet p;
    OVERLAPPED ov;
    BOOL ok, called = FALSE, cancel_ok = FALSE;
    int cancel = wait && wait != UNPLUG_WAIT;
    DWORD got = 0, start, entry, completion_ms = 0, budget, elapsed, signaled;
    /* The buffered form carries no data here: its DataBufferOffset stays 0. */
    DWORD code = buffered && direction == NONE ? SPT_BUFFERED : SPT_DIRECT;
    ZeroMemory(&p, sizeof(p));
    ZeroMemory(&ov, sizeof(ov));
    if (wait && !(cancel && cancel_sync)) ov.hEvent = event;
    p.length = (USHORT)FIELD_OFFSET(Packet, sense);
    p.path = address.path; p.target = address.target; p.lun = address.lun;
    p.cdb_len = len; p.sense_len = sizeof(p.sense); p.direction = direction;
    p.bytes = bytes; p.timeout = timeout;
    p.buffer = bytes ? data : NULL;
    p.sense_offset = FIELD_OFFSET(Packet, sense);
    memcpy(p.cdb, cdb, len);
    if (direction == DATA_IN) ZeroMemory(data, bytes);
    start = GetTickCount();
    if (cancel && cancel_sync) {
        SyncRequest io;
        ZeroMemory(&io, sizeof(io));
        io.packet = &p;
        io.name = name;
        io.code = code;
        if (!sync_cancel_command(&io, wait * 1000, &called, &cancel_ok, &completion_ms)) return 0;
        ok = io.ok;
        error = io.error;
        got = io.got;
    } else {
        entry = GetTickCount();
        if (wait) printf("BR io-entry cmd=%s tick=%lu\n", name, entry);
        ok = DeviceIoControl(writer, code, &p, sizeof(p), &p, sizeof(p), &got, wait ? &ov : NULL);
        error = ok ? 0 : GetLastError();
        if (wait)
            printf("BR io-submit cmd=%s ok=%u error=%lu result=%s ms=%lu\n", name, (unsigned)!!ok, error,
                   ok ? "inline" : error == ERROR_IO_PENDING ? "pending" : "failed", GetTickCount() - entry);
        if (wait && !ok && error == ERROR_IO_PENDING) {
            DWORD limit = cancel ? wait * 1000 : UNPLUG_WAIT_MS;
            DWORD at = 0, cancel_error;
            elapsed = GetTickCount() - start;
            budget = elapsed < limit ? limit - elapsed : 0;
            signaled = command_wait(event, name, cancel ? "before-cancel" : "handback", budget);
            if (cancel && signaled == WAIT_TIMEOUT) {
                /* CancelIo must run on the issuing thread on 2000 and XP. */
                called = TRUE;
                at = GetTickCount();
                cancel_ok = CancelIo(writer);
                cancel_error = cancel_ok ? 0 : GetLastError();
                printf("BR cancel-call cmd=%s api=CancelIo tick=%lu ok=%u error=%lu\n",
                       name, at, (unsigned)!!cancel_ok, cancel_error);
                signaled = command_wait(event, name, "handback", CANCEL_HANDBACK_MS);
            }
            if (signaled != WAIT_OBJECT_0) no_handback(name);
            ok = GetOverlappedResult(writer, &ov, &got, FALSE);
            error = ok ? 0 : GetLastError();
            if (error == ERROR_IO_INCOMPLETE) no_handback(name);
            if (called) completion_ms = GetTickCount() - at;
        }
    }
    last_ms = GetTickCount() - start;
    sk = asc = ascq = progress = 0;
    deferred = 0;
    last_bytes = 0;
    if (ok && !packet_reply(&p, got, bytes)) {
        ok = FALSE;
        error = ERROR_INVALID_DATA;
    }
    printf("BR cmd=%s opcode=0x%02x function=%u immed=%u spti=%s timeout=%lu start=%lu ms=%lu ioctl=%u error=%lu "
           "srb=unavailable scsi=%02x sense=%02x/%02x/%02x progress=%u bytes=%lu\n",
           name, cdb[0], (unsigned)(cdb[0] == 0x5b ? cdb[2] & 7 : cdb[0] == 0xa1 ? cdb[1] & 7 : 0),
           (unsigned)!!(cdb[1] & (cdb[0] == 0xa1 ? 16 : cdb[0] == 0x35 ? 2 : cdb[0] == 0x5b ? 1 : 0)),
           code == SPT_BUFFERED ? "buffered" : "direct", timeout, start, last_ms,
           (unsigned)ok, error, p.scsi, sk, asc, ascq, progress, last_bytes);
    if (called)
        printf("BR cancel completion_ms=%lu status=%lu\n", completion_ms, error);
    if (cancel) {
        if (cancel_sync && called && ok && p.scsi == 0)
            return 1; /* The rig checks normal class-path completion against the wire and model. */
        return cancel_ok && error == ERROR_OPERATION_ABORTED && completion_ms < CANCEL_HANDBACK_MS;
    }
    /* Media reads and writes move every byte; replies may be shorter. */
    if (!ok || p.scsi != 0) return 0;
    if (cdb[0] == 0x28 || cdb[0] == 0x2a) return p.bytes == bytes;
    return direction == NONE || p.bytes >= 8;
}

static int ready(DWORD timeout)
{
    BYTE tur[6] = {0}, sense[6] = {3, 0, 0, 0, 18, 0};
    DWORD start = GetTickCount();
    int good;
    do {
        good = command("tur", tur, 6, NONE, 0, 10, 0);
        if (good) return 1;
        if (deferred) return 0;
        /* UNIT ATTENTION, or NOT READY 04h with ASCQ 01h becoming ready,
         * 04h format in progress, 07h operation in progress (BLANK, CLOSE)
         * or 08h long write in progress (WRITE, SYNCHRONIZE CACHE). */
        if (!(sk == 6 || (sk == 2 && asc == 4 &&
                          (ascq == 1 || ascq == 4 || ascq == 7 || ascq == 8)))) return 0;
        if (command("request-sense", sense, 6, DATA_IN, 18, 10, 0)) {
            if (!decode(data, last_bytes)) return 0;
            printf("BR poll sense=%02x/%02x/%02x progress=%u\n", sk, asc, ascq, progress);
        } else if (deferred) {
            return 0;
        }
        Sleep(1000);
    } while (GetTickCount() - start < timeout * 1000);
    return 0;
}

static int probe(void)
{
    BYTE config[10] = {0x46, 1, 0, 0, 0, 0, 0, 0, 8, 0};
    BYTE disc[10] = {0x51, 0, 0, 0, 0, 0, 0, 0, 34, 0};
    if (!ready(30) || !command("configuration", config, 10, DATA_IN, 8, 20, 0)) return 0;
    printf("BR profile=%02x%02x\n", data[6], data[7]);
    if (!command("disc-info", disc, 10, DATA_IN, 34, 20, 0)) return 0;
    printf("BR disc state=%u last-session=%u tracks=%u\n", data[2] & 3, (data[2] >> 2) & 3, data[6]);
    return 1;
}

static int delayed(const char *name, BYTE op, BYTE immed, BYTE function, DWORD sec, DWORD wait)
{
    BYTE cdb[12] = {0};
    cdb[0] = op;
    cdb[1] = (BYTE)(op == 0xa1 ? function | (immed ? 0x10 : 0) :
                   immed ? (op == 0x35 ? 2 : 1) : 0);
    if (op == 0x5b) cdb[2] = function;
    if (op == 0x5b && function == 1) {
        cdb[4] = (BYTE)(track_no >> 8);
        cdb[5] = (BYTE)track_no;
    }
    return command(name, cdb, (UCHAR)(op == 0xa1 ? 12 : 10), NONE, 0, sec, wait) &&
           (!immed || ready(sec));
}

static int write_setup(DWORD *nwa)
{
    BYTE mode[10] = {0x55, 0x10, 0, 0, 0, 0, 0, 0, 60, 0};
    BYTE track[10] = {0x52, 1, 0, 0, 0, 0xff, 0, 0, 48, 0};
    ZeroMemory(data, 60);
    data[8] = 5; data[9] = 50; data[10] = 1; data[11] = 4; data[12] = 8;
    if (!command("mode-select", mode, 10, DATA_OUT, 60, 20, 0) ||
        !command("track-info", track, 10, DATA_IN, 48, 20, 0) || last_bytes < 16 ||
        !(data[7] & 1)) return 0;
    *nwa = be32(data + 12);
    /* Track number: byte 2 LSB, byte 32 MSB (MMC READ TRACK INFORMATION). */
    track_no = data[2] | (last_bytes > 32 ? (DWORD)data[32] << 8 : 0);
    printf("BR nwa=%lu track=%lu\n", *nwa, track_no);
    return 1;
}

static BYTE pattern(DWORD at)
{
    return (BYTE)((at * 131UL) ^ (at >> 8) ^ (at >> 17));
}

static int transfer(DWORD lba, DWORD mib, int writing)
{
    DWORD left = mib * 512, off, n, bytes, i, limit;
    BYTE cdb[10];
    SYSTEM_INFO system;
    GetSystemInfo(&system);
    limit = chunk_blocks(max_bytes, max_pages, system.dwPageSize, (DWORD)data % system.dwPageSize);
    if (!limit) {
        printf("BR transfer limit below one block\n");
        return 0;
    }
    for (off = 0; left; off += n, left -= n) {
        n = left < limit ? left : limit;
        bytes = n * BLOCK;
        ZeroMemory(cdb, sizeof(cdb));
        cdb[0] = (BYTE)(writing ? 0x2a : 0x28);
        put32(cdb + 2, lba + off);
        cdb[7] = (BYTE)(n >> 8); cdb[8] = (BYTE)n;
        if (writing)
            for (i = 0; i < bytes; ++i) data[i] = pattern(off * BLOCK + i);
        if (!command(writing ? "write" : "read", cdb, 10, (UCHAR)(writing ? DATA_OUT : DATA_IN), bytes, 60, 0)) return 0;
        if (!writing)
            for (i = 0; i < bytes; ++i)
                if (data[i] != pattern(off * BLOCK + i)) return 0;
    }
    if (!writing) printf("BR verify PASS mib=%lu lba=%lu\n", mib, lba);
    return 1;
}

static int is_sibling(HANDLE h, Address *where)
{
    DWORD got;
    return h != INVALID_HANDLE_VALUE &&
           DeviceIoControl(h, GET_ADDRESS, NULL, 0, where, sizeof(*where), &got, NULL) &&
           got == sizeof(*where) && where->length == sizeof(*where) && where->lun == 1 &&
           where->port == address.port && where->path == address.path && where->target == address.target;
}

static char find_sibling_volume(DWORD letters, int *mounted)
{
    char path[] = "X:\\TESTDATA.BIN", volume[] = "\\\\.\\X:";
    char letter;
    BYTE byte;
    Address where;
    DWORD n;
    HANDLE h, f;
    int same, readable;
    *mounted = 0;
    for (letter = 'A'; letter <= 'Z'; ++letter) {
        if (!(letters & (1UL << (letter - 'A')))) continue;
        volume[4] = letter;
        h = CreateFileA(volume, 0, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL);
        same = is_sibling(h, &where);
        if (h != INVALID_HANDLE_VALUE) CloseHandle(h);
        if (!same) continue;
        *mounted = 1;
        path[0] = letter;
        f = CreateFileA(path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE,
                        NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
        if (f == INVALID_HANDLE_VALUE) continue;
        readable = ReadFile(f, &byte, sizeof(byte), &n, NULL) && n == sizeof(byte);
        CloseHandle(f);
        if (!readable) continue;
        printf("BR sibling-drive %c: port=%u path=%u target=%u lun=%u\n", letter,
               where.port, where.path, where.target, where.lun);
        return letter;
    }
    return 0;
}

static int has_partition_one(HANDLE h)
{
    union {
        DRIVE_LAYOUT_INFORMATION layout;
        BYTE bytes[8 + 4 * sizeof(PARTITION_INFORMATION)];
    } info;
    DWORD got, i;
    if (!DeviceIoControl(h, IOCTL_DISK_GET_DRIVE_LAYOUT, NULL, 0, info.bytes,
                         sizeof(info), &got, NULL) || got < 8 ||
        info.layout.PartitionCount > (got - 8) / sizeof(PARTITION_INFORMATION))
        return 0;
    for (i = 0; i < info.layout.PartitionCount; ++i) {
        if (info.layout.PartitionEntry[i].PartitionNumber == 1 &&
            info.layout.PartitionEntry[i].RecognizedPartition) return 1;
    }
    return 0;
}

static void report_sibling_disk(void)
{
    static char devices[32768];
    char path[32], *name, *end;
    const char *id;
    Address where;
    HANDLE h;
    DWORD disk, candidate = (DWORD)-1;
    int partition = 0;
    if (!QueryDosDeviceA(NULL, devices, sizeof(devices))) return;
    for (name = devices; *name; name += strlen(name) + 1) {
        if (_strnicmp(name, "PhysicalDrive", 13)) continue;
        id = name + 13;
        if (*id < '0' || *id > '9') continue;
        disk = strtoul(id, &end, 10);
        if (*end || disk == (DWORD)-1) continue;
        sprintf(path, "\\\\.\\PhysicalDrive%lu", disk);
        h = CreateFileA(path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE,
                        NULL, OPEN_EXISTING, 0, NULL);
        if (h == INVALID_HANDLE_VALUE) continue;
        if (is_sibling(h, &where)) {
            if (candidate != (DWORD)-1) {
                CloseHandle(h);
                return;
            }
            candidate = disk;
            partition = has_partition_one(h);
        }
        CloseHandle(h);
    }
    if (partition) printf("BR sibling-disk=%lu\n", candidate);
}

static int sibling_ready(DWORD start)
{
    DWORD letters;
    int mounted, ready = 0;
    printf("BR sibling-start=%lu\n", start);
    if (GetTickCount() - start >= SIBLING_WAIT_MS) return -1;
    if (find_writer(0)) {
        letters = GetLogicalDrives();
        ready = find_sibling_volume(letters, &mounted) != 0;
        if (!ready && !mounted && letters && !(letters & (1UL << ('S' - 'A'))))
            report_sibling_disk();
    }
    return GetTickCount() - start >= SIBLING_WAIT_MS ? -1 : ready;
}

static DWORD WINAPI sibling(void *unused)
{
    char out[] = "X:\\BURNLOOP.BIN";
    BYTE b[4096], got[4096];
    HANDLE f;
    DWORD n, begin, status, i;
    (void)unused;
    out[0] = sibling_letter;
    for (i = 0; i < sizeof(b); ++i) b[i] = pattern(i);
    while (WaitForSingleObject(sibling_stop, 0) == WAIT_TIMEOUT) {
        begin = GetTickCount();
        f = CreateFileA(out, GENERIC_READ | GENERIC_WRITE, 0, NULL, CREATE_ALWAYS,
                        FILE_ATTRIBUTE_NORMAL | FILE_FLAG_WRITE_THROUGH, NULL);
        if (f == INVALID_HANDLE_VALUE) return 1;
        status = WriteFile(f, b, sizeof(b), &n, NULL) && n == sizeof(b) &&
                 FlushFileBuffers(f) && SetFilePointer(f, 0, NULL, FILE_BEGIN) == 0 &&
                 ReadFile(f, got, sizeof(got), &n, NULL) && n == sizeof(got) &&
                 !memcmp(b, got, sizeof(b));
        CloseHandle(f);
        printf("BR sibling start=%lu ms=%lu ok=%lu\n", begin, GetTickCount() - begin, status);
        if (!status) return 1;
        ++sibling_count;
        Sleep(500);
    }
    return 0;
}

/* SHA-256 (FIPS 180-2) in the program itself: Windows 2000 has no CryptoAPI
 * provider for it. "rdcubrn sha-selftest" checks it on the standard's
 * vectors. */
typedef struct {
    DWORD h[8], low, high, used;
    BYTE block[64];
} Sha256;

static const DWORD sha_k[64] = {
    0x428a2f98, 0x71374491, 0xb5c0fbcf, 0xe9b5dba5, 0x3956c25b, 0x59f111f1, 0x923f82a4, 0xab1c5ed5,
    0xd807aa98, 0x12835b01, 0x243185be, 0x550c7dc3, 0x72be5d74, 0x80deb1fe, 0x9bdc06a7, 0xc19bf174,
    0xe49b69c1, 0xefbe4786, 0x0fc19dc6, 0x240ca1cc, 0x2de92c6f, 0x4a7484aa, 0x5cb0a9dc, 0x76f988da,
    0x983e5152, 0xa831c66d, 0xb00327c8, 0xbf597fc7, 0xc6e00bf3, 0xd5a79147, 0x06ca6351, 0x14292967,
    0x27b70a85, 0x2e1b2138, 0x4d2c6dfc, 0x53380d13, 0x650a7354, 0x766a0abb, 0x81c2c92e, 0x92722c85,
    0xa2bfe8a1, 0xa81a664b, 0xc24b8b70, 0xc76c51a3, 0xd192e819, 0xd6990624, 0xf40e3585, 0x106aa070,
    0x19a4c116, 0x1e376c08, 0x2748774c, 0x34b0bcb5, 0x391c0cb3, 0x4ed8aa4a, 0x5b9cca4f, 0x682e6ff3,
    0x748f82ee, 0x78a5636f, 0x84c87814, 0x8cc70208, 0x90befffa, 0xa4506ceb, 0xbef9a3f7, 0xc67178f2
};

#define ROR(x, n) (((x) >> (n)) | ((x) << (32 - (n))))

static void sha_block(Sha256 *s, const BYTE *p)
{
    DWORD w[64], v[8], t1, t2;
    int i;
    for (i = 0; i < 16; ++i) w[i] = be32(p + 4 * i);
    for (i = 16; i < 64; ++i)
        w[i] = (ROR(w[i - 2], 17) ^ ROR(w[i - 2], 19) ^ (w[i - 2] >> 10)) + w[i - 7] +
               (ROR(w[i - 15], 7) ^ ROR(w[i - 15], 18) ^ (w[i - 15] >> 3)) + w[i - 16];
    for (i = 0; i < 8; ++i) v[i] = s->h[i];
    for (i = 0; i < 64; ++i) {
        t1 = v[7] + (ROR(v[4], 6) ^ ROR(v[4], 11) ^ ROR(v[4], 25)) + ((v[4] & v[5]) ^ (~v[4] & v[6])) +
             sha_k[i] + w[i];
        t2 = (ROR(v[0], 2) ^ ROR(v[0], 13) ^ ROR(v[0], 22)) + ((v[0] & v[1]) ^ (v[0] & v[2]) ^ (v[1] & v[2]));
        v[7] = v[6]; v[6] = v[5]; v[5] = v[4]; v[4] = v[3] + t1;
        v[3] = v[2]; v[2] = v[1]; v[1] = v[0]; v[0] = t1 + t2;
    }
    for (i = 0; i < 8; ++i) s->h[i] += v[i];
}

static void sha_init(Sha256 *s)
{
    static const DWORD start[8] = {
        0x6a09e667, 0xbb67ae85, 0x3c6ef372, 0xa54ff53a, 0x510e527f, 0x9b05688c, 0x1f83d9ab, 0x5be0cd19
    };
    memcpy(s->h, start, sizeof(start));
    s->low = s->high = s->used = 0;
}

static void sha_add(Sha256 *s, const BYTE *p, DWORD n)
{
    DWORD take;
    /* The message length in bytes, 64 bits as two DWORDs. */
    if (s->low + n < s->low) ++s->high;
    s->low += n;
    while (n) {
        take = 64 - s->used < n ? 64 - s->used : n;
        memcpy(s->block + s->used, p, take);
        s->used += take;
        p += take;
        n -= take;
        if (s->used == 64) {
            sha_block(s, s->block);
            s->used = 0;
        }
    }
}

static void sha_end(Sha256 *s, BYTE *digest)
{
    static const BYTE pad = 0x80, zero = 0;
    BYTE tail[8];
    DWORD high = (s->high << 3) | (s->low >> 29), low = s->low << 3, i;
    sha_add(s, &pad, 1);
    while (s->used != 56) sha_add(s, &zero, 1);
    put32(tail, high);
    put32(tail + 4, low);
    sha_add(s, tail, 8);
    for (i = 0; i < 8; ++i) put32(digest + 4 * i, s->h[i]);
}

static int hash_file(const char *path)
{
    Sha256 s;
    HANDLE file;
    BYTE buf[8192], digest[32];
    DWORD n, i;
    BOOL ok = FALSE;
    file = CreateFileA(path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL,
                       OPEN_EXISTING, 0, NULL);
    if (file == INVALID_HANDLE_VALUE) {
        printf("BR hash-error=%lu path=%s\n", GetLastError(), path);
        return 0;
    }
    sha_init(&s);
    while (ReadFile(file, buf, sizeof(buf), &n, NULL)) {
        if (!n) {
            ok = TRUE;
            break;
        }
        sha_add(&s, buf, n);
    }
    if (ok) {
        sha_end(&s, digest);
        printf("BR sha256=");
        for (i = 0; i < sizeof(digest); ++i) printf("%02x", digest[i]);
        printf(" path=%s\n", path);
    } else {
        printf("BR hash-error=%lu path=%s\n", GetLastError(), path);
    }
    CloseHandle(file);
    return ok != FALSE;
}

/* FIPS 180-2 appendix B: "abc", the 448-bit two-block message and one
 * million "a" (in pieces of 1000 bytes), and the empty message. */
static int sha_selftest(void)
{
    static const char *text[] = {
        "", "abc", "abcdbcdecdefdefgefghfghighijhijkijkljklmklmnlmnomnopnopq", NULL
    };
    static const char *want[] = {
        "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855",
        "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad",
        "248d6a61d20638b8e5c026930c3e6039a33ce45964ff2167f6ecedd419db06c1",
        "cdc76e5c9914fb9281a1c7e284d73e67f1809a48a497200e046d39ccc7112cd0"
    };
    Sha256 s;
    BYTE digest[32], a[1000];
    char hex[65];
    int i, j, good = 1;
    memset(a, 'a', sizeof(a));
    for (i = 0; i < 4; ++i) {
        sha_init(&s);
        if (text[i]) {
            sha_add(&s, (const BYTE *)text[i], (DWORD)strlen(text[i]));
        } else {
            for (j = 0; j < 1000; ++j) sha_add(&s, a, sizeof(a));
        }
        sha_end(&s, digest);
        for (j = 0; j < 32; ++j) sprintf(hex + 2 * j, "%02x", digest[j]);
        printf("BR sha-selftest vector=%d %s sha256=%s\n", i, strcmp(hex, want[i]) ? "FAIL" : "PASS", hex);
        if (strcmp(hex, want[i])) good = 0;
    }
    return good;
}

static DWORD number(int argc, char **argv, int i, DWORD fallback)
{
    char *end;
    DWORD value;
    if (argc <= i) return fallback;
    value = strtoul(argv[i], &end, 10);
    return *argv[i] && !*end ? value : (DWORD)-1;
}

static int write_once(DWORD *lba)
{
    return write_setup(lba) && transfer(*lba, 1, 1);
}

static int close_both(BYTE immed, DWORD sec)
{
    return delayed("close-track", 0x5b, immed, 1, sec, 0) &&
           delayed("close-session", 0x5b, immed, 2, sec, 0);
}

static int sibling_test(DWORD sec, int blank)
{
    HANDLE thread;
    DWORD code = 1, lba = 0;
    int good, mounted;
    sibling_letter = find_sibling_volume(GetLogicalDrives(), &mounted);
    if (!sibling_letter) {
        printf("E0 CHECK sibling-ready FAIL RIG - readable LUN 1 volume disappeared before %s\n",
               blank ? "BLANK" : "CLOSE TRACK");
        return 0;
    }
    if (!blank && !write_once(&lba)) return 0;
    sibling_stop = CreateEvent(NULL, TRUE, FALSE, NULL);
    if (!sibling_stop) return 0;
    thread = CreateThread(NULL, 0, sibling, NULL, 0, NULL);
    if (!thread) {
        CloseHandle(sibling_stop);
        return 0;
    }
    good = blank ? delayed("blank", 0xa1, 0, 1, sec, 0) :
                   delayed("close-track", 0x5b, 0, 1, sec, 0);
    SetEvent(sibling_stop);
    if (WaitForSingleObject(thread, 30000) == WAIT_OBJECT_0) {
        if (!GetExitCodeThread(thread, &code)) code = 1;
        CloseHandle(sibling_stop);
    }
    printf("BR sibling-end loops=%lu exit=%lu\n", sibling_count, code);
    CloseHandle(thread);
    return good && !code && sibling_count &&
           (blank ? probe() : delayed("close-session", 0x5b, 0, 2, sec, 0) && transfer(lba, 1, 0));
}

static int optical_services(HKEY parent, unsigned depth)
{
    DWORD i, name_len, type, size;
    LONG status;
    char name[256], service[256];
    HKEY child;
    int seen = 0;
    if (!depth) {
        size = sizeof(service) - 1;
        status = RegQueryValueExA(parent, "Service", NULL, &type, (BYTE *)service, &size);
        if (status != ERROR_SUCCESS || type != REG_SZ || !size || size >= sizeof(service)) return 0;
        service[size] = 0;
        if (_stricmp(service, "cdrom")) return 0;
        printf("Service REG_SZ cdrom\n");
        return 1;
    }
    for (i = 0;; ++i) {
        name_len = sizeof(name);
        status = RegEnumKeyExA(parent, i, name, &name_len, NULL, NULL, NULL, NULL);
        if (status == ERROR_NO_MORE_ITEMS) break;
        if (status != ERROR_SUCCESS) {
            printf("BR binding-enum error=%ld\n", status);
            break;
        }
        status = RegOpenKeyExA(parent, name, 0, KEY_READ, &child);
        if (status != ERROR_SUCCESS) {
            printf("BR binding-child error=%ld\n", status);
            continue;
        }
        seen |= optical_services(child, depth - 1);
        RegCloseKey(child);
    }
    return seen;
}

static int binding(void)
{
    HKEY devices;
    int good;
    LONG status = RegOpenKeyExA(HKEY_LOCAL_MACHINE,
                               "SYSTEM\\CurrentControlSet\\Enum\\RDCUUAS\\"
                               "CDROM&VEN_QEMU&PROD_MMC_WRITER&REV_1.0",
                                0, KEY_READ, &devices);
    if (status != ERROR_SUCCESS) {
        printf("BR binding-open error=%ld\n", status);
        return 0;
    }
    good = optical_services(devices, 1);
    RegCloseKey(devices);
    return good;
}

static int open_overlapped_writer(void)
{
    CloseHandle(writer);
    writer = open_letter(root[0], FILE_FLAG_OVERLAPPED);
    event = CreateEvent(NULL, TRUE, FALSE, NULL);
    return writer != INVALID_HANDLE_VALUE && event;
}

static int cancel_close(DWORD sec, DWORD after)
{
    /* The optical class can hold DeviceIoControl inside dispatch on 7.
     * Keep the synchronous handle and target the issuing thread there. */
    cancel_sync = (CancelThreadIo)GetProcAddress(GetModuleHandleA("kernel32.dll"), "CancelSynchronousIo");
    if (!cancel_sync && !open_overlapped_writer()) return 0;
    if (!delayed("close-track", 0x5b, 0, 1, sec, after)) return 0;
    if (!cancel_sync) {
        CloseHandle(writer);
        writer = open_letter(root[0], 0);
    }
    return writer != INVALID_HANDLE_VALUE && probe();
}

static int run(int argc, char **argv)
{
    const char *step = argc > 1 ? argv[1] : "";
    DWORD x = number(argc, argv, 2, 0), sec = number(argc, argv, 3, 480), type;
    DWORD lba = 0;
    int i, good;
    char *allocation;
    FILE *f;
    if (!strcmp(step, "binding")) return argc == 2 && binding();
    if (!strcmp(step, "sibling-ready")) {
        if (argc == 2) return sibling_ready(GetTickCount());
        return argc == 3 && x != (DWORD)-1 ? sibling_ready(x) : 0;
    }
    if (!strcmp(step, "spti-selftest")) return argc == 2 && spti_selftest();
    if (!strcmp(step, "sha-selftest")) return argc == 2 && sha_selftest();
    if (!strcmp(step, "hash")) {
        good = argc > 2;
        for (i = 2; i < argc; ++i)
            if (!hash_file(argv[i])) good = 0;
        return good;
    }
    if (!strcmp(step, "letter")) {
        if (argc != 3 || !find_writer(1)) return 0;
        f = fopen(argv[2], "wt");
        if (!f) return 0;
        fprintf(f, "%c:\n", root[0]);
        return fclose(f) == 0;
    }
    /* verify takes MIB and LBA; every other step SEC, 1 s to 4 h. */
    if (x == (DWORD)-1 || sec == (DWORD)-1) return 0;
    if (strcmp(step, "verify") && (!sec || sec > 14400)) return 0;
    if (!find_writer(1)) return 0;
    writer = open_letter(root[0], 0);
    allocation = (char *)VirtualAlloc(NULL, MAX_DATA + alignment, MEM_COMMIT | MEM_RESERVE,
                                      PAGE_READWRITE);
    if (writer == INVALID_HANDLE_VALUE || !allocation) {
        printf("BR open error=%lu\n", GetLastError());
        return 0;
    }
    data = (BYTE *)(((DWORD)allocation + alignment) & ~alignment);
    if (!probe()) return 0;
    if (!strcmp(step, "probe")) return 1;
    if (!strcmp(step, "blank")) {
        type = number(argc, argv, 4, (DWORD)-1);
        return argc == 5 && x <= 1 && type <= 1 && delayed("blank", 0xa1, (BYTE)x, (BYTE)type, sec, 0) && probe();
    }
    if (!strcmp(step, "flush")) return x <= 1 && delayed("flush", 0x35, (BYTE)x, 0, sec, 0);
    if (!strcmp(step, "close")) return x <= 1 && close_both((BYTE)x, sec);
    if (!strcmp(step, "verify")) return x && x <= 512 && transfer(sec, x, 0);
    if (!strcmp(step, "write")) return x && x <= 512 && write_setup(&lba) && transfer(lba, x, 1);
    if (!strcmp(step, "close-test"))
        return !x && write_once(&lba) && close_both(0, sec) && transfer(lba, 1, 0);
    if (!strcmp(step, "close-buffered")) {
        if (x || !write_once(&lba)) return 0;
        buffered = 1;
        good = close_both(0, sec);
        buffered = 0;
        return good && transfer(lba, 1, 0);
    }
    if (!strcmp(step, "flush-test"))
        return !x && write_once(&lba) && delayed("flush", 0x35, 0, 0, sec, 0) &&
               close_both(0, sec) && transfer(lba, 1, 0);
    if (!strcmp(step, "immed"))
        return x == 1 && delayed("blank", 0xa1, 1, 1, sec, 0) && write_once(&lba) &&
               delayed("flush", 0x35, 1, 0, sec, 0) && close_both(1, sec) && transfer(lba, 1, 0);
    if (!strcmp(step, "cancel"))
        return x && x < sec && write_once(&lba) && cancel_close(sec, x);
    if (!strcmp(step, "unplug")) {
        if (x || !write_once(&lba) || !open_overlapped_writer()) return 0;
        printf("E0 WANT cut uas\n");
        good = delayed("unplug-close", 0x5b, 0, 1, sec, UNPLUG_WAIT);
        printf("BR unplug alive error=%lu ms=%lu\n", error, last_ms);
        /* Pass: not GOOD (a Win32 error or a SCSI status other than GOOD)
         * within 60 s, the rule uasburn.py's unplug check reads too. */
        return !good && last_ms <= UNPLUG_WAIT_MS;
    }
    if (!strcmp(step, "sibling")) return !x && sibling_test(sec, 0);
    if (!strcmp(step, "sibling-blank")) return !x && sibling_test(sec, 1);
    printf("BR usage: unknown step %s\n", step);
    return 0;
}

int main(int argc, char **argv)
{
    int good;
    setvbuf(stdout, NULL, _IONBF, 0);
    good = run(argc, argv);
    if (writer && writer != INVALID_HANDLE_VALUE) CloseHandle(writer);
    if (event) CloseHandle(event);
    printf("BR %s\n", good > 0 ? "PASS" : "FAIL");
    return good < 0 ? 2 : good ? 0 : 1;
}
