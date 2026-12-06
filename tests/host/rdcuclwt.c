/*
 * rdcuclwt.c - host test of the URB adapter's pure part, src/adapt/
 * rdcuclau.c (design record 0031, section 6): every rule of rdcuclau.h,
 * from tables of this test's own written from the record and the kits'
 * headers, not from the code under test.
 *
 * Built and run by scripts/test-urbad.ps1. Prints one line for each
 * failed check ("FAIL: ...") and a last line "rdcuclwt: N checks, M
 * failures"; exits 0 only with no failure.
 *
 * Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
 */

#include <stdio.h>
#include <string.h>

#include "rdcuclau.h"

static unsigned long Checks;
static unsigned long Failures;

static void Check(int ok, const char *what, unsigned long a, unsigned long b)
{
    Checks++;
    if (!ok) {
        Failures++;
        printf("FAIL: %s (%lu, %lu)\n", what, a, b);
    }
}

/* got is evaluated once: it is often the call under test */
static void Eq(const char *what, unsigned long got, unsigned long want)
{
    Check(got == want, what, got, want);
}

#define EQ(what, got, want) Eq((what), (unsigned long)(got), (unsigned long)(want))

/* ------------------------------------------------------------------ */
/* The kits' numbers                                                  */
/* ------------------------------------------------------------------ */

/* Each value as the two kits' headers print it (record 0031, section 2):
   Windows 98 DDK usbdi.h and WDK 7.1 usb.h. */
static void TestNumbers(void)
{
    /* each expectation read from the kit's own header by the kit's
       name (the stream functions from rdc-usb-windows record 0011's
       table), not from rdcuclau.h */
    EQ("fn_select_configuration", RDCUCL_AU_FN_SELECT_CONFIGURATION, 0x0UL);
    EQ("fn_select_interface", RDCUCL_AU_FN_SELECT_INTERFACE, 0x1UL);
    EQ("fn_abort_pipe", RDCUCL_AU_FN_ABORT_PIPE, 0x2UL);
    EQ("fn_get_current_frame_number", RDCUCL_AU_FN_GET_CURRENT_FRAME_NUMBER, 0x7UL);
    EQ("fn_control_transfer", RDCUCL_AU_FN_CONTROL_TRANSFER, 0x8UL);
    EQ("fn_bulk_or_interrupt", RDCUCL_AU_FN_BULK_OR_INTERRUPT, 0x9UL);
    EQ("fn_isoch_transfer", RDCUCL_AU_FN_ISOCH_TRANSFER, 0xAUL);
    EQ("fn_get_descriptor_device", RDCUCL_AU_FN_GET_DESCRIPTOR_DEVICE, 0xBUL);
    EQ("fn_set_descriptor_device", RDCUCL_AU_FN_SET_DESCRIPTOR_DEVICE, 0xCUL);
    EQ("fn_set_feature_device", RDCUCL_AU_FN_SET_FEATURE_DEVICE, 0xDUL);
    EQ("fn_set_feature_interface", RDCUCL_AU_FN_SET_FEATURE_INTERFACE, 0xEUL);
    EQ("fn_set_feature_endpoint", RDCUCL_AU_FN_SET_FEATURE_ENDPOINT, 0xFUL);
    EQ("fn_clear_feature_device", RDCUCL_AU_FN_CLEAR_FEATURE_DEVICE, 0x10UL);
    EQ("fn_clear_feature_interface", RDCUCL_AU_FN_CLEAR_FEATURE_INTERFACE, 0x11UL);
    EQ("fn_clear_feature_endpoint", RDCUCL_AU_FN_CLEAR_FEATURE_ENDPOINT, 0x12UL);
    EQ("fn_get_status_device", RDCUCL_AU_FN_GET_STATUS_DEVICE, 0x13UL);
    EQ("fn_get_status_interface", RDCUCL_AU_FN_GET_STATUS_INTERFACE, 0x14UL);
    EQ("fn_get_status_endpoint", RDCUCL_AU_FN_GET_STATUS_ENDPOINT, 0x15UL);
    EQ("fn_vendor_device", RDCUCL_AU_FN_VENDOR_DEVICE, 0x17UL);
    EQ("fn_vendor_interface", RDCUCL_AU_FN_VENDOR_INTERFACE, 0x18UL);
    EQ("fn_vendor_endpoint", RDCUCL_AU_FN_VENDOR_ENDPOINT, 0x19UL);
    EQ("fn_class_device", RDCUCL_AU_FN_CLASS_DEVICE, 0x1AUL);
    EQ("fn_class_interface", RDCUCL_AU_FN_CLASS_INTERFACE, 0x1BUL);
    EQ("fn_class_endpoint", RDCUCL_AU_FN_CLASS_ENDPOINT, 0x1CUL);
    EQ("fn_reset_pipe", RDCUCL_AU_FN_RESET_PIPE, 0x1EUL);
    EQ("fn_class_other", RDCUCL_AU_FN_CLASS_OTHER, 0x1FUL);
    EQ("fn_vendor_other", RDCUCL_AU_FN_VENDOR_OTHER, 0x20UL);
    EQ("fn_get_status_other", RDCUCL_AU_FN_GET_STATUS_OTHER, 0x21UL);
    EQ("fn_clear_feature_other", RDCUCL_AU_FN_CLEAR_FEATURE_OTHER, 0x22UL);
    EQ("fn_set_feature_other", RDCUCL_AU_FN_SET_FEATURE_OTHER, 0x23UL);
    EQ("fn_get_descriptor_endpoint", RDCUCL_AU_FN_GET_DESCRIPTOR_ENDPOINT, 0x24UL);
    EQ("fn_set_descriptor_endpoint", RDCUCL_AU_FN_SET_DESCRIPTOR_ENDPOINT, 0x25UL);
    EQ("fn_get_configuration", RDCUCL_AU_FN_GET_CONFIGURATION, 0x26UL);
    EQ("fn_get_interface", RDCUCL_AU_FN_GET_INTERFACE, 0x27UL);
    EQ("fn_get_descriptor_interface", RDCUCL_AU_FN_GET_DESCRIPTOR_INTERFACE, 0x28UL);
    EQ("fn_set_descriptor_interface", RDCUCL_AU_FN_SET_DESCRIPTOR_INTERFACE, 0x29UL);
    EQ("fn_open_static_streams", RDCUCL_AU_FN_OPEN_STATIC_STREAMS, 0x35UL);
    EQ("fn_close_static_streams", RDCUCL_AU_FN_CLOSE_STATIC_STREAMS, 0x36UL);
    EQ("tf_in", RDCUCL_AU_TF_IN, 0x1UL);
    EQ("tf_short_ok", RDCUCL_AU_TF_SHORT_OK, 0x2UL);
    EQ("tf_asap", RDCUCL_AU_TF_ASAP, 0x4UL);
    EQ("us_success", RDCUCL_AU_US_SUCCESS, 0x0UL);
    EQ("us_pending", RDCUCL_AU_US_PENDING, 0x40000000UL);
    EQ("us_stall_pid", RDCUCL_AU_US_STALL_PID, 0xC0000004UL);
    EQ("us_dev_not_responding", RDCUCL_AU_US_DEV_NOT_RESPONDING, 0xC0000005UL);
    EQ("us_data_overrun", RDCUCL_AU_US_DATA_OVERRUN, 0xC0000008UL);
    EQ("us_data_underrun", RDCUCL_AU_US_DATA_UNDERRUN, 0xC0000009UL);
    EQ("us_babble_detected", RDCUCL_AU_US_BABBLE_DETECTED, 0xC0000012UL);
    EQ("us_endpoint_halted", RDCUCL_AU_US_ENDPOINT_HALTED, 0xC0000030UL);
    EQ("us_no_memory", RDCUCL_AU_US_NO_MEMORY, 0x80000100UL);
    EQ("us_invalid_urb_function", RDCUCL_AU_US_INVALID_URB_FUNCTION, 0x80000200UL);
    EQ("us_invalid_parameter", RDCUCL_AU_US_INVALID_PARAMETER, 0x80000300UL);
    EQ("us_error_busy", RDCUCL_AU_US_ERROR_BUSY, 0x80000400UL);
    EQ("us_invalid_pipe_handle", RDCUCL_AU_US_INVALID_PIPE_HANDLE, 0x80000600UL);
    EQ("us_no_bandwidth", RDCUCL_AU_US_NO_BANDWIDTH, 0x80000700UL);
    EQ("us_error_short_transfer", RDCUCL_AU_US_ERROR_SHORT_TRANSFER, 0x80000900UL);
    EQ("us_bad_start_frame", RDCUCL_AU_US_BAD_START_FRAME, 0xC0000A00UL);
    EQ("us_isoch_request_failed", RDCUCL_AU_US_ISOCH_REQUEST_FAILED, 0xC0000B00UL);
    EQ("us_not_supported", RDCUCL_AU_US_NOT_SUPPORTED, 0xC0000E00UL);
    EQ("us_insufficient_resources", RDCUCL_AU_US_INSUFFICIENT_RESOURCES, 0xC0001000UL);
    EQ("us_timeout", RDCUCL_AU_US_TIMEOUT, 0xC0006000UL);
    EQ("us_device_gone", RDCUCL_AU_US_DEVICE_GONE, 0xC0007000UL);
    EQ("us_canceled_98", RDCUCL_AU_US_CANCELED_98, 0x10000UL);
    EQ("us_canceling_98", RDCUCL_AU_US_CANCELING_98, 0x20000UL);
    EQ("us_canceled", RDCUCL_AU_US_CANCELED, 0xC0010000UL);
    EQ("us_iso_not_accessed", RDCUCL_AU_US_ISO_NOT_ACCESSED, 0xC0020000UL);
    EQ("nt_device_busy", RDCUCL_AU_NT_DEVICE_BUSY, 0x80000011UL);
    EQ("nt_unsuccessful", RDCUCL_AU_NT_UNSUCCESSFUL, 0xC0000001UL);
    EQ("nt_invalid_parameter", RDCUCL_AU_NT_INVALID_PARAMETER, 0xC000000DUL);
    EQ("nt_no_such_device", RDCUCL_AU_NT_NO_SUCH_DEVICE, 0xC000000EUL);
    EQ("nt_invalid_device_request", RDCUCL_AU_NT_INVALID_DEVICE_REQUEST, 0xC0000010UL);
    EQ("nt_delete_pending", RDCUCL_AU_NT_DELETE_PENDING, 0xC0000056UL);
    EQ("nt_insufficient_resources", RDCUCL_AU_NT_INSUFFICIENT_RESOURCES, 0xC000009AUL);
    EQ("nt_device_not_connected", RDCUCL_AU_NT_DEVICE_NOT_CONNECTED, 0xC000009DUL);
    EQ("nt_io_timeout", RDCUCL_AU_NT_IO_TIMEOUT, 0xC00000B5UL);
    EQ("nt_not_supported", RDCUCL_AU_NT_NOT_SUPPORTED, 0xC00000BBUL);
    EQ("nt_cancelled", RDCUCL_AU_NT_CANCELLED, 0xC0000120UL);
    EQ("nt_device_removed", RDCUCL_AU_NT_DEVICE_REMOVED, 0xC00002B6UL);
    EQ("ws_f_client_recovers", RDCUCL_AU_WS_F_CLIENT_RECOVERS, 0x1UL);
    EQ("ws_f_client_mask", RDCUCL_AU_WS_F_CLIENT_MASK, 0xFFFFUL);
    EQ("ws_f_ack_contract", RDCUCL_AU_WS_F_ACK_CONTRACT, 0x10000UL);
    EQ("ws_f_hc_flagged", RDCUCL_AU_WS_F_HC_FLAGGED, 0x20000UL);
    EQ("ws_success", RDCUCL_AU_WS_SUCCESS, 0x0UL);
    EQ("ws_no_controller", RDCUCL_AU_WS_NO_CONTROLLER, 0x1UL);
    EQ("ws_no_endpoint", RDCUCL_AU_WS_NO_ENDPOINT, 0x2UL);
    EQ("ws_invalid_pipe", RDCUCL_AU_WS_INVALID_PIPE, 0x3UL);
    EQ("ws_invalid_request", RDCUCL_AU_WS_INVALID_REQUEST, 0x4UL);
    EQ("ws_already_open", RDCUCL_AU_WS_ALREADY_OPEN, 0x5UL);
    EQ("ws_not_open", RDCUCL_AU_WS_NOT_OPEN, 0x6UL);
    EQ("ws_no_resources", RDCUCL_AU_WS_NO_RESOURCES, 0x7UL);
    EQ("ws_failed", RDCUCL_AU_WS_FAILED, 0x8UL);
    EQ("ws_max", RDCUCL_AU_WS_MAX, 0x1FUL);
    /* the contract's flag deliberately equals no Windows bit (record 0002,
       section 9; rdcuclle.h) */
    Check(RDCUCL_STREAMS_HC_FLAGGED != RDCUCL_AU_WS_F_HC_FLAGGED, "hc flag apart", RDCUCL_STREAMS_HC_FLAGGED, RDCUCL_AU_WS_F_HC_FLAGGED);
}

/* ------------------------------------------------------------------ */
/* An answer as the contract's status                                 */
/* ------------------------------------------------------------------ */

struct MapRow { unsigned long Nt; unsigned long Usbd; unsigned long How; long Want; const char *What; };

static const struct MapRow MapRows[] = {
    { 0x00000000UL, 0x00000000UL, 0, RDCUCL_OK, "success" },
    { 0x00000102UL, 0x00000000UL, 0, RDCUCL_OK, "STATUS_TIMEOUT is a success code" },
    { 0x00000000UL, 0x00000000UL, 1, RDCUCL_OK, "ended in time though the timer ran" },
    { 0xC0000120UL, 0x00010000UL, 1, RDCUCL_E_TIMEOUT, "timed out, 98 form" },
    { 0xC0000120UL, 0xC0010000UL, 1, RDCUCL_E_TIMEOUT, "timed out, 7.1 form" },
    { 0x00000000UL, 0xC0000004UL, 1, RDCUCL_E_TIMEOUT, "timer then a stall" },
    { 0xC0000001UL, 0xC0000004UL, 0, RDCUCL_E_STALL, "stall, halted state" },
    { 0xC0000001UL, 0x80000004UL, 0, RDCUCL_E_STALL, "stall, error state" },
    { 0xC0000001UL, 0xC0000030UL, 0, RDCUCL_E_STALL, "endpoint halted" },
    { 0xC0000120UL, 0x00010000UL, 0, RDCUCL_E_CANCELLED, "98 canceled, no state bit" },
    { 0x00000000UL, 0x00010000UL, 0, RDCUCL_E_CANCELLED, "98 canceled, IRP success" },
    { 0xC0000120UL, 0x00020000UL, 0, RDCUCL_E_CANCELLED, "98 canceling" },
    { 0xC0000001UL, 0x00020000UL, 0, RDCUCL_E_CANCELLED, "98 canceling, IRP unsuccessful" },
    { 0xC0000120UL, 0xC0010000UL, 0, RDCUCL_E_CANCELLED, "7.1 canceled" },
    { 0xC0000001UL, 0x80010000UL, 0, RDCUCL_E_CANCELLED, "canceled code, error state" },
    { 0xC0000001UL, 0xC0020000UL, 0, RDCUCL_E_IO, "7.1 iso not accessed is not a cancel" },
    { 0xC0000120UL, 0x00000000UL, 0, RDCUCL_E_CANCELLED, "IRP cancelled, URB untouched" },
    { 0xC000009DUL, 0xC0007000UL, 0, RDCUCL_E_GONE, "device gone" },
    { 0xC0000001UL, 0xC0007000UL, 0, RDCUCL_E_GONE, "device gone, IRP unsuccessful" },
    { 0xC000009DUL, 0xC0000005UL, 0, RDCUCL_E_GONE, "not responding, IRP not connected" },
    { 0xC0000001UL, 0xC0000005UL, 0, RDCUCL_E_IO, "not responding" },
    { 0xC000000EUL, 0x00000000UL, 0, RDCUCL_E_GONE, "no such device" },
    { 0xC00002B6UL, 0x00000000UL, 0, RDCUCL_E_GONE, "device removed" },
    { 0xC0000056UL, 0x00000000UL, 0, RDCUCL_E_GONE, "delete pending" },
    { 0xC0000001UL, 0x80000700UL, 0, RDCUCL_E_NOBW, "no bandwidth" },
    { 0xC0000001UL, 0xC0000A00UL, 0, RDCUCL_E_BAD_FRAME, "a start frame refused (draft 0.3)" },
    { 0x00000000UL, 0x80000A00UL, 0, RDCUCL_E_BAD_FRAME, "a start frame refused, error state" },
    { 0xC0000001UL, 0xC0000B00UL, 0, RDCUCL_E_IO, "every packet failed: an interval lost" },
    { 0xC00000BBUL, 0xC0000E00UL, 0, RDCUCL_E_NOT_SUPPLIED, "not supported" },
    { 0xC0000001UL, 0x80000200UL, 0, RDCUCL_E_NOT_SUPPLIED, "invalid URB function" },
    { 0xC00000BBUL, 0x00000000UL, 0, RDCUCL_E_NOT_SUPPLIED, "IRP not supported" },
    { 0xC0000010UL, 0x00000000UL, 0, RDCUCL_E_NOT_SUPPLIED, "IRP invalid device request" },
    { 0xC000000DUL, 0x80000300UL, 0, RDCUCL_E_PARAM, "invalid parameter" },
    { 0xC000000DUL, 0x80000600UL, 0, RDCUCL_E_PARAM, "invalid pipe handle" },
    { 0xC000000DUL, 0x00000000UL, 0, RDCUCL_E_PARAM, "IRP invalid parameter" },
    { 0xC0000001UL, 0x80000100UL, 0, RDCUCL_E_NOMEM, "98 no memory" },
    { 0xC000009AUL, 0xC0001000UL, 0, RDCUCL_E_NOMEM, "insufficient resources" },
    { 0xC000009AUL, 0x00000000UL, 0, RDCUCL_E_NOMEM, "IRP insufficient resources" },
    { 0xC0000001UL, 0xC0000012UL, 0, RDCUCL_E_BABBLE, "babble" },
    { 0xC0000001UL, 0xC0000008UL, 0, RDCUCL_E_BABBLE, "data overrun" },
    { 0xC0000001UL, 0xC0000009UL, 0, RDCUCL_E_SHORT, "data underrun" },
    { 0xC0000001UL, 0x80000900UL, 0, RDCUCL_E_SHORT, "error short transfer" },
    { 0xC0000001UL, 0x80000400UL, 0, RDCUCL_E_BUSY, "busy" },
    { 0x80000011UL, 0x00000000UL, 0, RDCUCL_E_BUSY, "IRP device busy" },
    { 0xC0000001UL, 0xC0006000UL, 0, RDCUCL_E_TIMEOUT, "7.1 timeout" },
    { 0xC00000B5UL, 0x00000000UL, 0, RDCUCL_E_TIMEOUT, "IRP io timeout" },
    { 0xC0000001UL, 0xC0000001UL, 0, RDCUCL_E_IO, "crc" },
    { 0xC0000001UL, 0xC0000003UL, 0, RDCUCL_E_IO, "toggle mismatch" },
    { 0xC0000001UL, 0x80000800UL, 0, RDCUCL_E_IO, "internal hc error" },
    { 0xC0000001UL, 0x00000000UL, 0, RDCUCL_E_IO, "IRP unsuccessful, URB success" },
    { 0x00000000UL, 0x40000000UL, 0, RDCUCL_E_IO, "left pending" },
    { 0x00000000UL, 0x00000004UL, 0, RDCUCL_E_IO, "a code with no state bit" },
    { 0x00000000UL, 0xC0000001UL, 0, RDCUCL_E_IO, "a URB error with IRP success" }
};

static void TestMap(void)
{
    unsigned long i;
    char what[96];

    for (i = 0; i < sizeof(MapRows) / sizeof(MapRows[0]); i++) {
        sprintf(what, "map: %s", MapRows[i].What);
        EQ(what, RdcuClAuMapStatus(MapRows[i].Nt, MapRows[i].Usbd, MapRows[i].How), MapRows[i].Want);
    }
}

/* ------------------------------------------------------------------ */
/* A control transfer                                                 */
/* ------------------------------------------------------------------ */

struct CtlRow {
    unsigned char Setup[8];
    long Want;
    unsigned long Fn;
    unsigned long Flags;
    const char *What;
};

#define CIN (RDCUCL_AU_TF_IN | RDCUCL_AU_TF_SHORT_OK)

static const struct CtlRow CtlRows[] = {
    { { 0x80, 6, 0x00, 1, 0, 0, 18, 0 }, RDCUCL_OK, 0x0B, CIN, "GET_DESCRIPTOR device" },
    { { 0x81, 6, 0x00, 0x22, 1, 0, 0x40, 0 }, RDCUCL_OK, 0x28, CIN, "GET_DESCRIPTOR interface (HID report)" },
    { { 0x82, 6, 0x00, 0x05, 0x81, 0, 7, 0 }, RDCUCL_OK, 0x24, CIN, "GET_DESCRIPTOR endpoint" },
    { { 0x83, 6, 0x00, 0x01, 0, 0, 8, 0 }, RDCUCL_OK, 0x08, CIN, "GET_DESCRIPTOR other: whole" },
    { { 0x00, 6, 0x00, 0x01, 0, 0, 0, 0 }, RDCUCL_OK, 0x08, 0, "GET_DESCRIPTOR as OUT: whole" },
    { { 0x00, 7, 0x00, 0x03, 0, 0, 4, 0 }, RDCUCL_OK, 0x0C, 0, "SET_DESCRIPTOR device" },
    { { 0x01, 7, 0x00, 0x03, 0, 0, 4, 0 }, RDCUCL_OK, 0x29, 0, "SET_DESCRIPTOR interface" },
    { { 0x02, 7, 0x00, 0x03, 0, 0, 4, 0 }, RDCUCL_OK, 0x25, 0, "SET_DESCRIPTOR endpoint" },
    { { 0x80, 0, 0, 0, 0, 0, 2, 0 }, RDCUCL_OK, 0x13, CIN, "GET_STATUS device" },
    { { 0x81, 0, 0, 0, 2, 0, 2, 0 }, RDCUCL_OK, 0x14, CIN, "GET_STATUS interface" },
    { { 0x82, 0, 0, 0, 0x81, 0, 2, 0 }, RDCUCL_OK, 0x15, CIN, "GET_STATUS endpoint" },
    { { 0x83, 0, 0, 0, 1, 0, 2, 0 }, RDCUCL_OK, 0x21, CIN, "GET_STATUS other" },
    { { 0x80, 0, 0, 0, 0, 0, 4, 0 }, RDCUCL_OK, 0x08, CIN, "GET_STATUS of 4 bytes: whole" },
    { { 0x80, 0, 1, 0, 0, 0, 2, 0 }, RDCUCL_OK, 0x08, CIN, "GET_STATUS with a value: whole" },
    { { 0x00, 1, 1, 0, 0, 0, 0, 0 }, RDCUCL_OK, 0x10, 0, "CLEAR_FEATURE device" },
    { { 0x01, 1, 0, 0, 1, 0, 0, 0 }, RDCUCL_OK, 0x11, 0, "CLEAR_FEATURE interface" },
    { { 0x02, 1, 0, 0, 0x81, 0, 0, 0 }, RDCUCL_OK, 0x12, 0, "CLEAR_FEATURE endpoint halt" },
    { { 0x03, 1, 0, 0, 1, 0, 0, 0 }, RDCUCL_OK, 0x22, 0, "CLEAR_FEATURE other" },
    { { 0x02, 1, 0, 0, 0x81, 0, 2, 0 }, RDCUCL_OK, 0x08, 0, "CLEAR_FEATURE with data: whole" },
    { { 0x00, 3, 1, 0, 0, 0, 0, 0 }, RDCUCL_OK, 0x0D, 0, "SET_FEATURE device" },
    { { 0x01, 3, 0, 0, 1, 0, 0, 0 }, RDCUCL_OK, 0x0E, 0, "SET_FEATURE interface" },
    { { 0x02, 3, 0, 0, 0x01, 0, 0, 0 }, RDCUCL_OK, 0x0F, 0, "SET_FEATURE endpoint" },
    { { 0x03, 3, 4, 0, 1, 0, 0, 0 }, RDCUCL_OK, 0x23, 0, "SET_FEATURE other" },
    { { 0x80, 8, 0, 0, 0, 0, 1, 0 }, RDCUCL_OK, 0x26, CIN, "GET_CONFIGURATION" },
    { { 0x81, 8, 0, 0, 0, 0, 1, 0 }, RDCUCL_OK, 0x08, CIN, "GET_CONFIGURATION to an interface: whole" },
    { { 0x81, 10, 0, 0, 3, 0, 1, 0 }, RDCUCL_OK, 0x27, CIN, "GET_INTERFACE" },
    { { 0x80, 10, 0, 0, 3, 0, 1, 0 }, RDCUCL_OK, 0x08, CIN, "GET_INTERFACE to the device: whole" },
    { { 0x82, 12, 0, 0, 0x81, 0, 2, 0 }, RDCUCL_OK, 0x08, CIN, "SYNCH_FRAME: whole" },
    { { 0x00, 5, 3, 0, 0, 0, 0, 0 }, RDCUCL_E_NOT_SUPPLIED, 0, 0, "SET_ADDRESS refused" },
    { { 0x00, 9, 1, 0, 0, 0, 0, 0 }, RDCUCL_E_NOT_SUPPLIED, 0, 0, "SET_CONFIGURATION refused" },
    { { 0x01, 11, 1, 0, 0, 0, 0, 0 }, RDCUCL_E_NOT_SUPPLIED, 0, 0, "SET_INTERFACE refused" },
    { { 0x00, 11, 1, 0, 0, 0, 0, 0 }, RDCUCL_E_NOT_SUPPLIED, 0, 0, "SET_INTERFACE to the device refused" },
    { { 0x21, 11, 1, 0, 0, 0, 0, 0 }, RDCUCL_OK, 0x1B, 0, "class request 11 is not SET_INTERFACE" },
    { { 0x41, 5, 1, 0, 0, 0, 0, 0 }, RDCUCL_OK, 0x18, 0, "vendor request 5 is not SET_ADDRESS" },
    { { 0xA1, 0xFE, 0, 0, 0, 0, 1, 0 }, RDCUCL_OK, 0x1B, CIN, "class interface IN (GET_MAX_LUN)" },
    { { 0x21, 0xFF, 0, 0, 0, 0, 0, 0 }, RDCUCL_OK, 0x1B, 0, "class interface OUT (Bulk-Only reset)" },
    { { 0x20, 1, 0, 0, 0, 0, 0, 0 }, RDCUCL_OK, 0x1A, 0, "class device" },
    { { 0x22, 1, 0, 1, 0x81, 0, 3, 0 }, RDCUCL_OK, 0x1C, 0, "class endpoint (UAC sampling rate)" },
    { { 0xA3, 0, 0, 0, 1, 0, 4, 0 }, RDCUCL_OK, 0x1F, CIN, "class other" },
    { { 0xC0, 0x01, 0, 0, 0, 0, 8, 0 }, RDCUCL_OK, 0x17, CIN, "vendor device" },
    { { 0x41, 0x01, 0, 0, 0, 0, 0, 0 }, RDCUCL_OK, 0x18, 0, "vendor interface" },
    { { 0x42, 0x01, 0, 0, 0, 0, 0, 0 }, RDCUCL_OK, 0x19, 0, "vendor endpoint" },
    { { 0xC3, 0x01, 0, 0, 0, 0, 2, 0 }, RDCUCL_OK, 0x20, CIN, "vendor other" },
    { { 0x24, 0x01, 0, 0, 0, 0, 0, 0 }, RDCUCL_OK, 0x08, 0, "class, reserved recipient: whole" },
    { { 0xE0, 0x01, 0, 0, 0, 0, 2, 0 }, RDCUCL_OK, 0x08, CIN, "reserved type: whole" },
    { { 0x60, 5, 0, 0, 0, 0, 0, 0 }, RDCUCL_OK, 0x08, 0, "reserved type request 5: whole, not refused" }
};

static void TestControl(void)
{
    unsigned long i;
    char what[120];
    RDCUCL_AU_CONTROL c;
    unsigned char s[8];
    long r;

    for (i = 0; i < sizeof(CtlRows) / sizeof(CtlRows[0]); i++) {
        memset(&c, 0xEE, sizeof(c));
        r = RdcuClAuControlPlan(CtlRows[i].Setup, 255, 1, 1000, &c);
        sprintf(what, "control: %s: status", CtlRows[i].What);
        EQ(what, r, CtlRows[i].Want);
        if (r != RDCUCL_OK) {
            continue;
        }
        sprintf(what, "control: %s: function", CtlRows[i].What);
        EQ(what, c.Function, CtlRows[i].Fn);
        sprintf(what, "control: %s: flags", CtlRows[i].What);
        EQ(what, c.TransferFlags, CtlRows[i].Flags);
        sprintf(what, "control: %s: fields", CtlRows[i].What);
        Check(c.Request == CtlRows[i].Setup[1] &&
              c.Value == (CtlRows[i].Setup[2] | (CtlRows[i].Setup[3] << 8)) &&
              c.Index == (CtlRows[i].Setup[4] | (CtlRows[i].Setup[5] << 8)) &&
              c.Length == (CtlRows[i].Setup[6] | (CtlRows[i].Setup[7] << 8)) &&
              memcmp(c.Setup, CtlRows[i].Setup, 8) == 0, what, c.Value, c.Index);
        if (CtlRows[i].Setup[1] == 6 || CtlRows[i].Setup[1] == 7) {
            if ((CtlRows[i].Setup[0] & 0x60) == 0) {
                sprintf(what, "control: %s: descriptor", CtlRows[i].What);
                Check(c.DescriptorType == CtlRows[i].Setup[3] &&
                      c.DescriptorIndex == CtlRows[i].Setup[2] &&
                      c.LanguageId == (CtlRows[i].Setup[4] | (CtlRows[i].Setup[5] << 8)),
                      what, c.DescriptorType, c.LanguageId);
            }
        }
    }

    /* the refusals with nothing to send (rdcuclle.h, RdcuClDevControl) */
    memcpy(s, "\x80\x06\x00\x01\x00\x00\x12\x00", 8);
    EQ("control: setup NULL", RdcuClAuControlPlan(NULL, 255, 1, 1000, &c), RDCUCL_E_PARAM);
    EQ("control: out NULL", RdcuClAuControlPlan(s, 255, 1, 1000, NULL), RDCUCL_E_PARAM);
    EQ("control: timeout 0", RdcuClAuControlPlan(s, 255, 1, 0, &c), RDCUCL_E_PARAM);
    EQ("control: wLength above length", RdcuClAuControlPlan(s, 17, 1, 1000, &c), RDCUCL_E_PARAM);
    EQ("control: wLength at length", RdcuClAuControlPlan(s, 18, 1, 1000, &c), RDCUCL_OK);
    EQ("control: data stage, no buffer", RdcuClAuControlPlan(s, 18, 0, 1000, &c), RDCUCL_E_PARAM);
    s[6] = 0;
    EQ("control: no data stage, no buffer", RdcuClAuControlPlan(s, 0, 0, 1000, &c), RDCUCL_OK);
    s[6] = 0xFF;
    s[7] = 0xFF;
    EQ("control: wLength 65535", RdcuClAuControlPlan(s, 0x10000UL, 1, 1000, &c), RDCUCL_OK);
    EQ("control: wLength 65535 length", c.Length, 0xFFFF);
    EQ("control: max control", RDCUCL_AU_MAX_CONTROL, 0xFFFF);
    /* a refused request writes nothing */
    memset(&c, 0x5A, sizeof(c));
    memcpy(s, "\x00\x09\x01\x00\x00\x00\x00\x00", 8);
    RdcuClAuControlPlan(s, 0, 0, 1000, &c);
    Check(c.Function == 0x5A5A5A5AUL && c.Setup[0] == 0x5A, "control: refused writes nothing", c.Function, c.Setup[0]);
}

/* ------------------------------------------------------------------ */
/* A pipe and its transfers                                           */
/* ------------------------------------------------------------------ */

static const unsigned char EpBulkIn[7] = { 7, 5, 0x81, 2, 0x00, 0x02, 0 };
static const unsigned char EpBulkOut[7] = { 7, 5, 0x02, 2, 0x40, 0x00, 0 };
static const unsigned char EpIntIn[7] = { 7, 5, 0x83, 3, 0x08, 0x00, 10 };
static const unsigned char EpIsoIn[7] = { 7, 5, 0x84, 1, 0xC0, 0x00, 1 };
static const unsigned char EpIsoOut[7] = { 7, 5, 0x05, 0x05, 0xC0, 0x00, 1 };
static const unsigned char EpCtl[7] = { 7, 5, 0x00, 0, 0x40, 0x00, 0 };
static const unsigned char EpHiBw[7] = { 7, 5, 0x86, 3, 0x00, 0x14, 1 };

static void Done(RDCUCL_XFER *x) { (void)x; }

static void Caps(RDCUCL_PIPE_CAPS *c, unsigned long t, unsigned long l, unsigned long p, unsigned long iv)
{
    c->Transfers = t;
    c->MaxLength = l;
    c->MaxPackets = p;
    c->Interval = iv;
}

static void TestPipeInit(void)
{
    RDCUCL_PIPE_CAPS c;
    RDCUCL_AU_PIPE p;
    unsigned char bad[7];

    Caps(&c, 4, 4096, 0, 0);
    EQ("init: bulk in", RdcuClAuPipeInit(EpBulkIn, RDCUCL_SPEED_HIGH, &c, 64, &p), RDCUCL_OK);
    Check(p.State == RDCUCL_AU_P_OPEN && p.Type == RDCUCL_AU_EP_BULK && p.In == 1 &&
          p.MaxPacket == 512 && p.Transfers == 4 && p.MaxLength == 4096 &&
          p.MaxPackets == 0 && p.Streams == 0 && p.Inflight == 0, "init: bulk in fields", p.MaxPacket, p.Transfers);
    EQ("init: bulk out", RdcuClAuPipeInit(EpBulkOut, RDCUCL_SPEED_FULL, &c, 64, &p), RDCUCL_OK);
    Check(p.In == 0 && p.MaxPacket == 64, "init: bulk out fields", p.In, p.MaxPacket);
    EQ("init: high bandwidth size 10:0", (RdcuClAuPipeInit(EpHiBw, RDCUCL_SPEED_HIGH, &c, 64, &p), p.MaxPacket), 0x400);
    Caps(&c, 0, 4096, 0, 0);
    EQ("init: no transfers", RdcuClAuPipeInit(EpBulkIn, RDCUCL_SPEED_HIGH, &c, 64, &p), RDCUCL_E_PARAM);
    Caps(&c, 65, 4096, 0, 0);
    EQ("init: above the slots", RdcuClAuPipeInit(EpBulkIn, RDCUCL_SPEED_HIGH, &c, 64, &p), RDCUCL_E_PARAM);
    Caps(&c, 64, 4096, 0, 0);
    EQ("init: at the slots", RdcuClAuPipeInit(EpBulkIn, RDCUCL_SPEED_HIGH, &c, 64, &p), RDCUCL_OK);
    Caps(&c, 1, 0, 0, 0);
    EQ("init: MaxLength 0", RdcuClAuPipeInit(EpBulkIn, RDCUCL_SPEED_HIGH, &c, 64, &p), RDCUCL_E_PARAM);
    Caps(&c, 1, 0x10000UL, 0, 0);
    EQ("init: MaxLength 64 KB", RdcuClAuPipeInit(EpBulkIn, RDCUCL_SPEED_HIGH, &c, 64, &p), RDCUCL_OK);
    Caps(&c, 1, 0x200000UL, 0, 0);
    EQ("init: MaxLength 2 MiB", RdcuClAuPipeInit(EpBulkIn, RDCUCL_SPEED_HIGH, &c, 64, &p), RDCUCL_OK);
    Caps(&c, 1, 0x200001UL, 0, 0);
    EQ("init: MaxLength above 2 MiB", RdcuClAuPipeInit(EpBulkIn, RDCUCL_SPEED_HIGH, &c, 64, &p), RDCUCL_E_PARAM);
    EQ("init: max transfer", RDCUCL_AU_MAX_TRANSFER, 0x200000UL);
    Caps(&c, 1, 512, 1, 0);
    EQ("init: packets on bulk", RdcuClAuPipeInit(EpBulkIn, RDCUCL_SPEED_HIGH, &c, 64, &p), RDCUCL_E_PARAM);
    Caps(&c, 1, 512, 0, 1);
    EQ("init: interval on bulk", RdcuClAuPipeInit(EpBulkIn, RDCUCL_SPEED_HIGH, &c, 64, &p), RDCUCL_E_PARAM);
    Caps(&c, 1, 1920, 0, 0);
    EQ("init: iso without packets", RdcuClAuPipeInit(EpIsoIn, RDCUCL_SPEED_FULL, &c, 64, &p), RDCUCL_E_PARAM);
    Caps(&c, 1, 1920, 10, 0);
    EQ("init: iso", RdcuClAuPipeInit(EpIsoIn, RDCUCL_SPEED_FULL, &c, 64, &p), RDCUCL_OK);
    EQ("init: iso type", p.Type, RDCUCL_AU_EP_ISOCH);
    Caps(&c, 1, 1920, 10, 1);
    EQ("init: interval on iso", RdcuClAuPipeInit(EpIsoIn, RDCUCL_SPEED_FULL, &c, 64, &p), RDCUCL_E_PARAM);
    Caps(&c, 1, 8, 0, 255);
    EQ("init: interrupt 255 full speed", RdcuClAuPipeInit(EpIntIn, RDCUCL_SPEED_FULL, &c, 64, &p), RDCUCL_OK);
    Caps(&c, 1, 8, 0, 256);
    EQ("init: interrupt 256 full speed", RdcuClAuPipeInit(EpIntIn, RDCUCL_SPEED_FULL, &c, 64, &p), RDCUCL_E_PARAM);
    Caps(&c, 1, 8, 0, 16);
    EQ("init: interrupt 16 high speed", RdcuClAuPipeInit(EpIntIn, RDCUCL_SPEED_HIGH, &c, 64, &p), RDCUCL_OK);
    Caps(&c, 1, 8, 0, 17);
    EQ("init: interrupt 17 high speed", RdcuClAuPipeInit(EpIntIn, RDCUCL_SPEED_HIGH, &c, 64, &p), RDCUCL_E_PARAM);
    EQ("init: interrupt 17 super speed", RdcuClAuPipeInit(EpIntIn, RDCUCL_SPEED_SUPER, &c, 64, &p), RDCUCL_E_PARAM);
    Caps(&c, 1, 8, 0, 0);
    EQ("init: control endpoint", RdcuClAuPipeInit(EpCtl, RDCUCL_SPEED_FULL, &c, 64, &p), RDCUCL_E_PARAM);
    memcpy(bad, EpBulkIn, 7);
    bad[0] = 6;
    EQ("init: short descriptor", RdcuClAuPipeInit(bad, RDCUCL_SPEED_FULL, &c, 64, &p), RDCUCL_E_PARAM);
    memcpy(bad, EpBulkIn, 7);
    bad[1] = 4;
    EQ("init: not an endpoint", RdcuClAuPipeInit(bad, RDCUCL_SPEED_FULL, &c, 64, &p), RDCUCL_E_PARAM);
    memcpy(bad, EpBulkIn, 7);
    bad[4] = 0;
    bad[5] = 0;
    EQ("init: packet size 0", RdcuClAuPipeInit(bad, RDCUCL_SPEED_FULL, &c, 64, &p), RDCUCL_E_PARAM);
    EQ("init: no descriptor", RdcuClAuPipeInit(NULL, RDCUCL_SPEED_FULL, &c, 64, &p), RDCUCL_E_PARAM);
    EQ("init: no caps", RdcuClAuPipeInit(EpBulkIn, RDCUCL_SPEED_FULL, NULL, 64, &p), RDCUCL_E_PARAM);
    /* a refused init leaves the pipe as it was */
    memset(&p, 0x33, sizeof(p));
    Caps(&c, 0, 8, 0, 0);
    RdcuClAuPipeInit(EpBulkIn, RDCUCL_SPEED_FULL, &c, 64, &p);
    EQ("init: refused writes nothing", p.State, 0x33333333UL);
}

static void TestAdmit(void)
{
    RDCUCL_PIPE_CAPS c;
    RDCUCL_AU_PIPE p;
    RDCUCL_XFER x;
    RDCUCL_ISO_PACKET k[2];
    unsigned char buf[64];
    unsigned long s;

    Caps(&c, 2, 64, 0, 0);
    RdcuClAuPipeInit(EpBulkOut, RDCUCL_SPEED_FULL, &c, 64, &p);
    memset(&x, 0, sizeof(x));
    x.Buffer = buf;
    x.Length = 64;
    x.Complete = Done;
    EQ("admit: first", RdcuClAuAdmit(&p, &x), RDCUCL_OK);
    EQ("admit: second", RdcuClAuAdmit(&p, &x), RDCUCL_OK);
    EQ("admit: beyond Transfers", RdcuClAuAdmit(&p, &x), RDCUCL_E_BUSY);
    EQ("admit: inflight 2", p.Inflight, 2);
    RdcuClAuRetire(&p);
    EQ("admit: retired", p.Inflight, 1);
    EQ("admit: again after a retire", RdcuClAuAdmit(&p, &x), RDCUCL_OK);
    RdcuClAuRetire(&p);
    RdcuClAuRetire(&p);
    RdcuClAuRetire(&p);
    EQ("admit: retire stops at 0", p.Inflight, 0);
    RdcuClAuRetire(NULL);

    /* the refusals in their order: the drain rule's states first */
    for (s = RDCUCL_AU_P_DRAINING; s <= RDCUCL_AU_P_SHUT; s++) {
        p.State = s;
        x.Complete = NULL;
        EQ("admit: refused state before PARAM", RdcuClAuAdmit(&p, &x), RDCUCL_E_REFUSED);
        x.Complete = Done;
        EQ("admit: refused state", RdcuClAuAdmit(&p, &x), RDCUCL_E_REFUSED);
    }
    EQ("admit: refused counts nothing", p.Inflight, 0);
    p.State = RDCUCL_AU_P_CLOSED;
    EQ("admit: closed", RdcuClAuAdmit(&p, &x), RDCUCL_E_PARAM);
    p.State = 99;
    EQ("admit: unknown state", RdcuClAuAdmit(&p, &x), RDCUCL_E_PARAM);
    p.State = RDCUCL_AU_P_OPEN;
    x.Complete = NULL;
    EQ("admit: no Complete", RdcuClAuAdmit(&p, &x), RDCUCL_E_PARAM);
    x.Complete = Done;
    x.Length = 65;
    EQ("admit: above MaxLength", RdcuClAuAdmit(&p, &x), RDCUCL_E_PARAM);
    x.Length = 1;
    x.Buffer = NULL;
    EQ("admit: no buffer", RdcuClAuAdmit(&p, &x), RDCUCL_E_PARAM);
    x.Length = 0;
    EQ("admit: zero length, no buffer", RdcuClAuAdmit(&p, &x), RDCUCL_OK);
    RdcuClAuRetire(&p);
    x.Buffer = buf;
    x.Length = 8;
    x.StreamId = 1;
    EQ("admit: stream id without streams", RdcuClAuAdmit(&p, &x), RDCUCL_E_PARAM);
    p.Streams = 4;
    x.StreamId = 0;
    EQ("admit: stream 0 with streams", RdcuClAuAdmit(&p, &x), RDCUCL_E_PARAM);
    x.StreamId = 5;
    EQ("admit: stream above the grant", RdcuClAuAdmit(&p, &x), RDCUCL_E_PARAM);
    x.StreamId = 4;
    EQ("admit: last stream", RdcuClAuAdmit(&p, &x), RDCUCL_OK);
    x.StreamId = 1;
    EQ("admit: first stream", RdcuClAuAdmit(&p, &x), RDCUCL_OK);
    EQ("admit: streams share Transfers", RdcuClAuAdmit(&p, &x), RDCUCL_E_BUSY);
    p.Inflight = 0;
    p.Streams = 0;
    x.StreamId = 0;
    x.Packets = k;
    x.PacketCount = 1;
    EQ("admit: packets on bulk", RdcuClAuAdmit(&p, &x), RDCUCL_E_PARAM);
    x.Packets = NULL;
    EQ("admit: a count on bulk", RdcuClAuAdmit(&p, &x), RDCUCL_E_PARAM);
    x.PacketCount = 0;
    p.Inflight = 2;
    x.Length = 65;
    EQ("admit: PARAM before BUSY", RdcuClAuAdmit(&p, &x), RDCUCL_E_PARAM);
    EQ("admit: null pipe", RdcuClAuAdmit(NULL, &x), RDCUCL_E_PARAM);
    EQ("admit: null transfer", RdcuClAuAdmit(&p, NULL), RDCUCL_E_PARAM);

    Caps(&c, 1, 384, 2, 0);
    RdcuClAuPipeInit(EpIsoIn, RDCUCL_SPEED_FULL, &c, 64, &p);
    x.Length = 384;
    x.Packets = NULL;
    x.PacketCount = 0;
    EQ("admit: iso without packets", RdcuClAuAdmit(&p, &x), RDCUCL_E_PARAM);
    x.Packets = k;
    x.PacketCount = 3;
    EQ("admit: iso above MaxPackets", RdcuClAuAdmit(&p, &x), RDCUCL_E_PARAM);
    x.PacketCount = 2;
    k[0].Offset = 0;
    k[0].Length = 192;
    k[1].Offset = 192;
    k[1].Length = 192;
    EQ("admit: iso", RdcuClAuAdmit(&p, &x), RDCUCL_OK);
    x.PacketCount = 0;
    p.Inflight = 0;
    EQ("admit: iso count 0", RdcuClAuAdmit(&p, &x), RDCUCL_E_PARAM);
    /* the packets' form judged inside the admission, after the drain
       rule's states (rdcuclle.h) */
    x.PacketCount = 2;
    k[1].Offset = 200;
    EQ("admit: iso gap", RdcuClAuAdmit(&p, &x), RDCUCL_E_PARAM);
    EQ("admit: iso gap counts nothing", p.Inflight, 0);
    p.State = RDCUCL_AU_P_DRAINING;
    EQ("admit: iso gap while draining", RdcuClAuAdmit(&p, &x), RDCUCL_E_REFUSED);
    p.State = RDCUCL_AU_P_OPEN;
    k[1].Offset = 192;
    k[1].Length = 191;
    EQ("admit: iso short of Length", RdcuClAuAdmit(&p, &x), RDCUCL_E_PARAM);
    k[1].Length = 192;
    p.Inflight = 1;
    k[1].Offset = 200;
    EQ("admit: iso PARAM before BUSY", RdcuClAuAdmit(&p, &x), RDCUCL_E_PARAM);
    EQ("admit: iso PARAM counts nothing", p.Inflight, 1);
    k[1].Offset = 192;
    EQ("admit: iso BUSY", RdcuClAuAdmit(&p, &x), RDCUCL_E_BUSY);
}

static void TestBulk(void)
{
    RDCUCL_PIPE_CAPS c;
    RDCUCL_AU_PIPE in;
    RDCUCL_AU_PIPE out;
    RDCUCL_XFER x;
    RDCUCL_AU_BULK b;
    unsigned char buf[1024];
    unsigned long a;

    Caps(&c, 1, 1024, 0, 0);
    RdcuClAuPipeInit(EpBulkIn, RDCUCL_SPEED_HIGH, &c, 64, &in);
    RdcuClAuPipeInit(EpBulkOut, RDCUCL_SPEED_FULL, &c, 64, &out);
    memset(&x, 0, sizeof(x));
    x.Buffer = buf;
    x.Complete = Done;

    x.Length = 512;
    RdcuClAuBulkPlan(&in, &x, &b);
    Check(b.TransferFlags == (RDCUCL_AU_TF_IN | RDCUCL_AU_TF_SHORT_OK) && b.ZeroPacket == 0, "bulk: IN flags", b.TransferFlags, b.ZeroPacket);
    x.Flags = RDCUCL_XF_ZERO_PACKET;
    RdcuClAuBulkPlan(&in, &x, &b);
    EQ("bulk: no zero packet on an IN", b.ZeroPacket, 0);
    x.Flags = 0;
    x.Length = 128;
    RdcuClAuBulkPlan(&out, &x, &b);
    Check(b.TransferFlags == 0 && b.ZeroPacket == 0, "bulk: OUT, no flag", b.TransferFlags, b.ZeroPacket);
    x.Flags = RDCUCL_XF_ZERO_PACKET;
    RdcuClAuBulkPlan(&out, &x, &b);
    EQ("bulk: OUT 128 of 64: zero packet", b.ZeroPacket, 1);
    x.Length = 64;
    RdcuClAuBulkPlan(&out, &x, &b);
    EQ("bulk: OUT 64 of 64: zero packet", b.ZeroPacket, 1);
    x.Length = 100;
    RdcuClAuBulkPlan(&out, &x, &b);
    EQ("bulk: OUT 100 of 64: none", b.ZeroPacket, 0);
    x.Length = 0;
    RdcuClAuBulkPlan(&out, &x, &b);
    EQ("bulk: OUT 0: none (the transfer is the packet)", b.ZeroPacket, 0);
    x.Flags = RDCUCL_XF_SHORT_OK;
    x.Length = 64;
    RdcuClAuBulkPlan(&out, &x, &b);
    EQ("bulk: SHORT_OK alone: none", b.ZeroPacket, 0);

    x.Flags = 0;
    x.Length = 512;
    a = 512;
    EQ("bulk end: IN whole", RdcuClAuBulkEnd(&in, &x, RDCUCL_OK, RDCUCL_OK, &a), RDCUCL_OK);
    a = 13;
    EQ("bulk end: IN short", RdcuClAuBulkEnd(&in, &x, RDCUCL_OK, RDCUCL_OK, &a), RDCUCL_E_SHORT);
    EQ("bulk end: IN short keeps its bytes", a, 13);
    x.Flags = RDCUCL_XF_SHORT_OK;
    a = 13;
    EQ("bulk end: IN short allowed", RdcuClAuBulkEnd(&in, &x, RDCUCL_OK, RDCUCL_OK, &a), RDCUCL_OK);
    a = 600;
    EQ("bulk end: over-length IN is babble even with SHORT_OK",
       RdcuClAuBulkEnd(&in, &x, RDCUCL_OK, RDCUCL_OK, &a), RDCUCL_E_BABBLE);
    EQ("bulk end: held at Length", a, 512);
    x.Flags = 0;
    a = 0;
    EQ("bulk end: IN stall", RdcuClAuBulkEnd(&in, &x, RDCUCL_E_STALL, RDCUCL_OK, &a), RDCUCL_E_STALL);
    a = 0;
    EQ("bulk end: IN cancelled, not short", RdcuClAuBulkEnd(&in, &x, RDCUCL_E_CANCELLED, RDCUCL_OK, &a), RDCUCL_E_CANCELLED);
    x.Flags = RDCUCL_XF_ZERO_PACKET;
    x.Length = 128;
    a = 128;
    EQ("bulk end: OUT and zero packet", RdcuClAuBulkEnd(&out, &x, RDCUCL_OK, RDCUCL_OK, &a), RDCUCL_OK);
    a = 128;
    EQ("bulk end: zero packet failed", RdcuClAuBulkEnd(&out, &x, RDCUCL_OK, RDCUCL_E_STALL, &a), RDCUCL_E_STALL);
    EQ("bulk end: zero packet failed keeps the bytes", a, 128);
    a = 64;
    EQ("bulk end: data failed first", RdcuClAuBulkEnd(&out, &x, RDCUCL_E_IO, RDCUCL_E_STALL, &a), RDCUCL_E_IO);
    a = 100;
    EQ("bulk end: OUT short is not judged", RdcuClAuBulkEnd(&out, &x, RDCUCL_OK, RDCUCL_OK, &a), RDCUCL_OK);
    x.Flags = 0;
    a = 13;
    EQ("bulk end: IN ignores a zero packet status", RdcuClAuBulkEnd(&in, &x, RDCUCL_OK, RDCUCL_E_STALL, &a), RDCUCL_E_SHORT);
}

static void TestIso(void)
{
    RDCUCL_PIPE_CAPS c;
    RDCUCL_AU_PIPE in;
    RDCUCL_AU_PIPE out;
    RDCUCL_AU_PIPE bulk;
    RDCUCL_XFER x;
    RDCUCL_ISO_PACKET k[4];
    unsigned char buf[768];
    unsigned long f;
    unsigned long i;

    Caps(&c, 2, 768, 4, 0);
    RdcuClAuPipeInit(EpIsoIn, RDCUCL_SPEED_FULL, &c, 64, &in);
    RdcuClAuPipeInit(EpIsoOut, RDCUCL_SPEED_FULL, &c, 64, &out);
    Caps(&c, 1, 768, 0, 0);
    RdcuClAuPipeInit(EpBulkIn, RDCUCL_SPEED_FULL, &c, 64, &bulk);
    memset(&x, 0, sizeof(x));
    x.Buffer = buf;
    x.Complete = Done;
    x.Packets = k;
    x.Length = 768;
    x.PacketCount = 4;
    for (i = 0; i < 4; i++) {
        k[i].Offset = i * 192;
        k[i].Length = 192;
    }
    f = 99;
    EQ("iso: in", RdcuClAuIsoPlan(&in, &x, &f), RDCUCL_OK);
    EQ("iso: in flags", f, RDCUCL_AU_TF_IN | RDCUCL_AU_TF_SHORT_OK);
    EQ("iso: out", RdcuClAuIsoPlan(&out, &x, &f), RDCUCL_OK);
    EQ("iso: out flags", f, 0);
    x.Flags = RDCUCL_XF_ISO_ASAP;
    EQ("iso: asap", RdcuClAuIsoPlan(&out, &x, &f), RDCUCL_OK);
    EQ("iso: asap flag", f, RDCUCL_AU_TF_ASAP);
    EQ("iso: in asap", (RdcuClAuIsoPlan(&in, &x, &f), f), RDCUCL_AU_TF_IN | RDCUCL_AU_TF_SHORT_OK | RDCUCL_AU_TF_ASAP);
    x.Flags = 0;
    EQ("iso: on bulk", RdcuClAuIsoPlan(&bulk, &x, &f), RDCUCL_E_PARAM);
    k[2].Offset = 400;
    EQ("iso: a gap", RdcuClAuIsoPlan(&out, &x, &f), RDCUCL_E_PARAM);
    k[2].Offset = 384;
    k[1].Length = 191;
    EQ("iso: a packet short of the next", RdcuClAuIsoPlan(&out, &x, &f), RDCUCL_E_PARAM);
    k[1].Length = 192;
    k[3].Length = 191;
    EQ("iso: the last short of Length", RdcuClAuIsoPlan(&out, &x, &f), RDCUCL_E_PARAM);
    k[3].Length = 193;
    EQ("iso: the last past Length", RdcuClAuIsoPlan(&out, &x, &f), RDCUCL_E_PARAM);
    k[3].Length = 192;
    k[0].Length = 0;
    k[1].Offset = 0;
    k[1].Length = 384;
    EQ("iso: a packet of 0", RdcuClAuIsoPlan(&out, &x, &f), RDCUCL_E_PARAM);
    k[0].Length = 192;
    k[1].Offset = 192;
    k[1].Length = 192;
    k[0].Offset = 0;
    k[1].Offset = 192;
    k[2].Offset = 192;
    k[2].Length = 192;
    EQ("iso: out of order", RdcuClAuIsoPlan(&out, &x, &f), RDCUCL_E_PARAM);
    k[2].Offset = 384;
    x.PacketCount = 5;
    EQ("iso: above MaxPackets", RdcuClAuIsoPlan(&out, &x, &f), RDCUCL_E_PARAM);
    x.PacketCount = 0;
    EQ("iso: no packets", RdcuClAuIsoPlan(&out, &x, &f), RDCUCL_E_PARAM);
    /* one packet that starts past its buffer (a wrap if unchecked) */
    x.PacketCount = 1;
    k[0].Offset = 1000;
    k[0].Length = 0xFFFFFFFFUL - 1000UL + 769UL;
    EQ("iso: offset past Length", RdcuClAuIsoPlan(&out, &x, &f), RDCUCL_E_PARAM);
    k[0].Offset = 0;
    k[0].Length = 768;
    EQ("iso: one packet", RdcuClAuIsoPlan(&out, &x, &f), RDCUCL_OK);
    k[0].Offset = 64;
    k[0].Length = 704;
    EQ("iso: a leading gap", RdcuClAuIsoPlan(&out, &x, &f), RDCUCL_OK);
    x.Packets = NULL;
    EQ("iso: packets NULL", RdcuClAuIsoPlan(&out, &x, &f), RDCUCL_E_PARAM);

    k[0].Length = 192;
    k[0].Actual = 7;
    EQ("iso end: in got", RdcuClAuIsoPacketEnd(&in, &k[0], 0, 100), 100);
    Check(k[0].Actual == 100 && k[0].Status == RDCUCL_OK, "iso end: in packet", k[0].Actual, (unsigned long)k[0].Status);
    EQ("iso end: in over the room delivers nothing", RdcuClAuIsoPacketEnd(&in, &k[0], 0, 193), 0);
    Check(k[0].Actual == 0 && k[0].Status == RDCUCL_E_BABBLE, "iso end: in over the room is babble",
          k[0].Actual, (unsigned long)k[0].Status);
    EQ("iso end: in at the room", RdcuClAuIsoPacketEnd(&in, &k[0], 0, 192), 192);
    EQ("iso end: in error over the room", RdcuClAuIsoPacketEnd(&in, &k[0], 0xC0000001UL, 500), 0);
    EQ("iso end: in error over the room keeps its status", k[0].Status, RDCUCL_E_IO);
    EQ("iso end: in error", RdcuClAuIsoPacketEnd(&in, &k[0], 0xC0000001UL, 0), 0);
    EQ("iso end: in error status", k[0].Status, RDCUCL_E_IO);
    EQ("iso end: in not accessed", (RdcuClAuIsoPacketEnd(&in, &k[0], RDCUCL_AU_US_ISO_NOT_ACCESSED, 0), k[0].Status), RDCUCL_E_IO);
    EQ("iso end: out", RdcuClAuIsoPacketEnd(&out, &k[0], 0, 0), 192);
    EQ("iso end: out failed", RdcuClAuIsoPacketEnd(&out, &k[0], 0xC0000004UL, 192), 0);
    EQ("iso end: out failed status", k[0].Status, RDCUCL_E_STALL);
    EQ("iso end: 98 canceled", (RdcuClAuIsoPacketEnd(&out, &k[0], 0x00010000UL, 0), k[0].Status), RDCUCL_E_CANCELLED);

    /* draft 0.3: the transfer's end over its packets */
    {
        ULONG sum = 9;

        x.Packets = k;
        x.PacketCount = 2;
        k[0].Length = 192;
        k[1].Length = 192;
        (void)RdcuClAuIsoPacketEnd(&in, &k[0], 0, 100);
        (void)RdcuClAuIsoPacketEnd(&in, &k[1], 0xC0000005UL, 0);
        x.StartFrame = 5;
        EQ("iso transfer end: ran", RdcuClAuIsoEnd(&x, RDCUCL_OK, 1234, &sum), RDCUCL_OK);
        Check(sum == 100 && x.StartFrame == 1234 && k[0].Status == RDCUCL_OK && k[1].Status == RDCUCL_E_IO,
              "iso transfer end: the packets as they are, the frame given back", sum, x.StartFrame);
        (void)RdcuClAuIsoPacketEnd(&in, &k[0], 0, 100);
        (void)RdcuClAuIsoPacketEnd(&in, &k[1], 0xC0000005UL, 0);
        EQ("iso transfer end: did not run", RdcuClAuIsoEnd(&x, RDCUCL_E_IO, 77, &sum), RDCUCL_E_IO);
        Check(sum == 0 && k[0].Actual == 0 && k[0].Status == RDCUCL_E_IO && k[1].Status == RDCUCL_E_IO &&
              x.StartFrame == 77, "iso transfer end: no packet delivered", sum, (unsigned long)k[0].Status);
        (void)RdcuClAuIsoPacketEnd(&in, &k[0], 0, 100);
        (void)RdcuClAuIsoPacketEnd(&in, &k[1], 0, 50);
        EQ("iso transfer end: refused", RdcuClAuIsoEnd(&x, RDCUCL_E_BAD_FRAME, 8, &sum), RDCUCL_E_BAD_FRAME);
        Check(sum == 0 && k[0].Status == RDCUCL_E_BAD_FRAME && k[1].Status == RDCUCL_E_BAD_FRAME && k[1].Actual == 0,
              "iso transfer end: the refusal every packet's", sum, (unsigned long)k[1].Status);
        (void)RdcuClAuIsoPacketEnd(&in, &k[0], 0, 100);
        (void)RdcuClAuIsoPacketEnd(&in, &k[1], 0, 193);
        EQ("iso transfer end: an impossible packet", RdcuClAuIsoEnd(&x, RDCUCL_OK, 9, &sum), RDCUCL_OK);
        Check(sum == 100 && k[0].Status == RDCUCL_OK && k[1].Status == RDCUCL_E_BABBLE && k[1].Actual == 0,
              "iso transfer end: an impossible packet counts no bytes", sum, (unsigned long)k[1].Status);
    }
}

/* ------------------------------------------------------------------ */
/* The configuration descriptor                                       */
/* ------------------------------------------------------------------ */

/* A configuration of the test's own: interface 0 with a Bulk-Only
   alternate (two bulk endpoints, no companions) and a UAS alternate
   (four bulk endpoints, each with a companion and a pipe usage
   descriptor), interface 1 an interrupt endpoint with a class descriptor
   before it, an unknown descriptor between. */
static const unsigned char Cfg[] = {
    9, 2, 0, 0, 2, 1, 0, 0x80, 50,
    /* 9: interface 0 alt 0 */
    9, 4, 0, 0, 2, 8, 6, 0x50, 0,
    7, 5, 0x81, 2, 0x00, 0x04, 0,               /* 18 */
    6, 0x30, 4, 0, 0, 0,                        /* 25: companion, no streams */
    7, 5, 0x02, 2, 0x00, 0x04, 0,               /* 31 */
    6, 0x30, 4, 0, 0, 0,
    /* 44: interface 0 alt 1 */
    9, 4, 0, 1, 4, 8, 6, 0x62, 0,
    7, 5, 0x01, 2, 0x00, 0x04, 0,               /* 53: command OUT */
    6, 0x30, 0, 0, 0, 0,
    4, 0x24, 1, 0,                              /* pipe usage */
    7, 5, 0x82, 2, 0x00, 0x04, 0,               /* 70: status IN */
    6, 0x30, 0, 5, 0, 0,                        /* 77: 2^5 streams */
    4, 0x24, 2, 0,
    7, 5, 0x83, 2, 0x00, 0x04, 0,               /* 87: data IN */
    6, 0x30, 0, 16, 0, 0,                       /* 2^16 */
    4, 0x24, 3, 0,
    7, 5, 0x04, 2, 0x00, 0x04, 0,               /* 104: data OUT */
    6, 0x30, 0, 17, 0, 0,                       /* reserved */
    4, 0x24, 4, 0,
    /* 121: unknown */
    3, 0x7F, 0,
    /* 124: interface 1 alt 0 */
    9, 4, 1, 0, 1, 3, 1, 1, 0,
    9, 0x21, 0x11, 1, 0, 1, 0x22, 0x3F, 0,     /* 133: HID */
    7, 5, 0x85, 3, 0x08, 0x00, 4,               /* 142 */
    6, 0x30, 0, 3, 8, 0                         /* 149: interrupt companion */
};

/* Descriptors shorter than their form, each whole within its bLength. */
static const unsigned char Short8[] = {
    9, 2, 17, 0, 1, 1, 0, 0x80, 50,
    8, 4, 0, 0, 0, 8, 6, 0x50
};
static const unsigned char Short6[] = {
    9, 2, 24, 0, 1, 1, 0, 0x80, 50,
    9, 4, 0, 0, 1, 8, 6, 0x50, 0,
    6, 5, 0x81, 2, 0x00, 0x02
};

static void TestDescriptors(void)
{
    unsigned long len = sizeof(Cfg);
    unsigned long n;
    unsigned long ifn;
    unsigned long alt;
    unsigned long idx;
    unsigned char c[sizeof(Cfg)];

    EQ("cfg: size of the test's own", len, 155);
    n = 99;
    EQ("alt: 0/0", RdcuClAuAltEndpoints(Cfg, len, 0, 0, &n), RDCUCL_OK);
    EQ("alt: 0/0 count", n, 2);
    EQ("alt: 0/1", RdcuClAuAltEndpoints(Cfg, len, 0, 1, &n), RDCUCL_OK);
    EQ("alt: 0/1 count", n, 4);
    EQ("alt: 1/0", RdcuClAuAltEndpoints(Cfg, len, 1, 0, &n), RDCUCL_OK);
    EQ("alt: 1/0 count", n, 1);
    EQ("alt: 0/2 none", RdcuClAuAltEndpoints(Cfg, len, 0, 2, &n), RDCUCL_E_PARAM);
    EQ("alt: 2/0 none", RdcuClAuAltEndpoints(Cfg, len, 2, 0, &n), RDCUCL_E_PARAM);
    EQ("alt: count NULL", RdcuClAuAltEndpoints(Cfg, len, 0, 0, NULL), RDCUCL_E_PARAM);
    EQ("alt: config NULL", RdcuClAuAltEndpoints(NULL, len, 0, 0, &n), RDCUCL_E_PARAM);

    EQ("place: 18", RdcuClAuPipePlace(Cfg, len, Cfg + 18, &ifn, &alt, &idx), RDCUCL_OK);
    Check(ifn == 0 && alt == 0 && idx == 0, "place: 18 is 0/0 #0", alt, idx);
    EQ("place: 31", RdcuClAuPipePlace(Cfg, len, Cfg + 31, &ifn, &alt, &idx), RDCUCL_OK);
    Check(ifn == 0 && alt == 0 && idx == 1, "place: 31 is 0/0 #1", alt, idx);
    EQ("place: 53", RdcuClAuPipePlace(Cfg, len, Cfg + 53, &ifn, &alt, &idx), RDCUCL_OK);
    Check(ifn == 0 && alt == 1 && idx == 0, "place: 53 is 0/1 #0", alt, idx);
    EQ("place: 104", RdcuClAuPipePlace(Cfg, len, Cfg + 104, &ifn, &alt, &idx), RDCUCL_OK);
    Check(ifn == 0 && alt == 1 && idx == 3, "place: 104 is 0/1 #3", alt, idx);
    EQ("place: 142", RdcuClAuPipePlace(Cfg, len, Cfg + 142, &ifn, &alt, &idx), RDCUCL_OK);
    Check(ifn == 1 && alt == 0 && idx == 0, "place: 142 is 1/0 #0", ifn, idx);
    EQ("place: inside a descriptor", RdcuClAuPipePlace(Cfg, len, Cfg + 19, &ifn, &alt, &idx), RDCUCL_E_PARAM);
    EQ("place: a companion", RdcuClAuPipePlace(Cfg, len, Cfg + 25, &ifn, &alt, &idx), RDCUCL_E_PARAM);
    EQ("place: an interface", RdcuClAuPipePlace(Cfg, len, Cfg + 9, &ifn, &alt, &idx), RDCUCL_E_PARAM);
    EQ("place: outside", RdcuClAuPipePlace(Cfg, len, EpBulkIn, &ifn, &alt, &idx), RDCUCL_E_PARAM);
    EQ("place: NULL", RdcuClAuPipePlace(Cfg, len, NULL, &ifn, &alt, &idx), RDCUCL_E_PARAM);

    EQ("streams: 0/0 companion with 0", RdcuClAuEndpointStreams(Cfg, len, Cfg + 18), 0);
    EQ("streams: command pipe 0", RdcuClAuEndpointStreams(Cfg, len, Cfg + 53), 0);
    EQ("streams: 2^5", RdcuClAuEndpointStreams(Cfg, len, Cfg + 70), 32);
    EQ("streams: 2^16", RdcuClAuEndpointStreams(Cfg, len, Cfg + 87), 65536UL);
    EQ("streams: reserved 17", RdcuClAuEndpointStreams(Cfg, len, Cfg + 104), 0);
    EQ("streams: interrupt", RdcuClAuEndpointStreams(Cfg, len, Cfg + 142), 0);
    EQ("streams: not an endpoint of config", RdcuClAuEndpointStreams(Cfg, len, EpBulkIn), 0);
    EQ("streams: companion cut off", RdcuClAuEndpointStreams(Cfg, 82, Cfg + 70), 0);

    /* malformed: each a copy */
    memcpy(c, Cfg, len);
    c[121] = 1;
    EQ("bad: bLength 1", RdcuClAuAltEndpoints(c, len, 1, 0, &n), RDCUCL_E_PARAM);
    EQ("bad: past the alternate, not read", RdcuClAuAltEndpoints(c, len, 0, 0, &n), RDCUCL_OK);
    memcpy(c, Cfg, len);
    c[78] = 0x24;
    EQ("bad: no companion after 70", RdcuClAuEndpointStreams(c, len, c + 70), 0);
    memcpy(c, Cfg, len);
    c[149] = 7;
    EQ("bad: last runs past the end", RdcuClAuAltEndpoints(c, len, 1, 0, &n), RDCUCL_E_PARAM);
    memcpy(c, Cfg, len);
    c[44] = 8;
    EQ("bad: interface of 8", RdcuClAuAltEndpoints(c, len, 0, 1, &n), RDCUCL_E_PARAM);
    memcpy(c, Cfg, len);
    c[53] = 6;
    EQ("bad: endpoint of 6", RdcuClAuAltEndpoints(c, len, 0, 1, &n), RDCUCL_E_PARAM);
    memcpy(c, Cfg, len);
    c[13] = 3;
    EQ("bad: fewer endpoints than stated", RdcuClAuAltEndpoints(c, len, 0, 0, &n), RDCUCL_E_PARAM);
    EQ("bad: a place within the stated count", RdcuClAuPipePlace(c, len, c + 31, &ifn, &alt, &idx), RDCUCL_OK);
    memcpy(c, Cfg, len);
    c[13] = 1;
    EQ("bad: more endpoints than stated", RdcuClAuPipePlace(c, len, c + 31, &ifn, &alt, &idx), RDCUCL_E_PARAM);
    memcpy(c, Cfg, len);
    c[1] = 1;
    EQ("bad: not a configuration", RdcuClAuAltEndpoints(c, len, 0, 0, &n), RDCUCL_E_PARAM);
    memcpy(c, Cfg, len);
    c[0] = 8;
    EQ("bad: configuration of 8", RdcuClAuAltEndpoints(c, len, 0, 0, &n), RDCUCL_E_PARAM);
    EQ("bad: length 8", RdcuClAuAltEndpoints(Cfg, 8, 0, 0, &n), RDCUCL_E_PARAM);
    EQ("bad: a whole interface of 8", RdcuClAuAltEndpoints(Short8, sizeof(Short8), 0, 0, &n), RDCUCL_E_PARAM);
    EQ("bad: a whole endpoint of 6", RdcuClAuAltEndpoints(Short6, sizeof(Short6), 0, 0, &n), RDCUCL_E_PARAM);
    EQ("cut: 0/0 found within 44", RdcuClAuAltEndpoints(Cfg, 44, 0, 0, &n), RDCUCL_OK);
    EQ("cut: 0/0 whole at 38, its last companion cut", RdcuClAuAltEndpoints(Cfg, 38, 0, 0, &n), RDCUCL_OK);
    EQ("cut: 0/0 missing an endpoint at 31", RdcuClAuAltEndpoints(Cfg, 31, 0, 0, &n), RDCUCL_E_PARAM);
}

/* The speed of a configuration of one endpoint of the given type and
   wMaxPacketSize. */
static unsigned long SpeedOne(unsigned char type, unsigned long mps)
{
    unsigned char c[25] = {
        9, 2, 25, 0, 1, 1, 0, 0x80, 50,
        9, 4, 0, 0, 1, 0xFF, 0, 0, 0,
        7, 5, 0x81, 0, 0, 0, 1
    };

    c[21] = type;
    c[22] = (unsigned char)(mps & 0xFF);
    c[23] = (unsigned char)(mps >> 8);
    return RdcuClAuSpeedOf(c, sizeof(c));
}

/* A companion of two bytes; a whole companion followed by a descriptor
   of bLength 1. */
static const unsigned char Comp2[] = {
    9, 2, 27, 0, 1, 1, 0, 0x80, 50,
    9, 4, 0, 0, 1, 8, 6, 0x50, 0,
    7, 5, 0x81, 2, 0x00, 0x04, 0,
    2, 0x30
};
static const unsigned char CompBad[] = {
    9, 2, 34, 0, 1, 1, 0, 0x80, 50,
    9, 4, 0, 0, 1, 8, 6, 0x50, 0,
    7, 5, 0x81, 2, 0x00, 0x04, 0,
    6, 0x30, 0, 0, 0, 0,
    1, 0x7F, 0
};

static void TestSpeed(void)
{
    unsigned long n;

    EQ("speed: companions", RdcuClAuSpeedOf(Cfg, sizeof(Cfg)), RDCUCL_SPEED_SUPER);
    EQ("speed: no endpoint within 18", RdcuClAuSpeedOf(Cfg, 18), RDCUCL_SPEED_FULL);
    EQ("speed: refused walk", RdcuClAuSpeedOf(Short6, sizeof(Short6)), RDCUCL_SPEED_FULL);
    EQ("speed: a two-byte companion", RdcuClAuSpeedOf(Comp2, sizeof(Comp2)), RDCUCL_SPEED_FULL);
    EQ("speed: a companion, then a bad descriptor", RdcuClAuSpeedOf(CompBad, sizeof(CompBad)), RDCUCL_SPEED_FULL);
    EQ("walk: a two-byte companion refused", RdcuClAuAltEndpoints(Comp2, sizeof(Comp2), 0, 0, &n), RDCUCL_E_PARAM);
    EQ("speed: NULL", RdcuClAuSpeedOf(NULL, 25), RDCUCL_SPEED_FULL);
    EQ("speed: bulk 64", SpeedOne(2, 64), RDCUCL_SPEED_FULL);
    EQ("speed: bulk 512", SpeedOne(2, 512), RDCUCL_SPEED_HIGH);
    EQ("speed: bulk 8", SpeedOne(2, 8), RDCUCL_SPEED_FULL);
    EQ("speed: interrupt 8", SpeedOne(3, 8), RDCUCL_SPEED_FULL);
    EQ("speed: interrupt 64", SpeedOne(3, 64), RDCUCL_SPEED_FULL);
    EQ("speed: interrupt 65", SpeedOne(3, 65), RDCUCL_SPEED_HIGH);
    EQ("speed: interrupt 8, two a microframe", SpeedOne(3, 0x0808), RDCUCL_SPEED_HIGH);
    EQ("speed: interrupt 8, three a microframe", SpeedOne(3, 0x1008), RDCUCL_SPEED_HIGH);
    EQ("speed: iso 1023", SpeedOne(1, 1023), RDCUCL_SPEED_FULL);
    EQ("speed: iso 1024", SpeedOne(1, 1024), RDCUCL_SPEED_HIGH);
    EQ("speed: iso 192, three a microframe", SpeedOne(1, 0x10C0), RDCUCL_SPEED_HIGH);
    EQ("speed: control endpoint 512 is not bulk", SpeedOne(0, 512), RDCUCL_SPEED_FULL);
}

/* The fit of a configuration to a High Speed link (record 0052, section
   5): a SuperSpeed UAS-like configuration, two alternates, bulk 1024 with
   companions, an interrupt 1024 and an isochronous 1024 beside them, and
   a bulk 512 and a bulk 64 that stay. */
static const unsigned char FitCfg[] = {
    9, 2, 89, 0, 1, 1, 0, 0x80, 50,
    9, 4, 0, 0, 2, 8, 6, 0x50, 0,
    7, 5, 0x81, 2, 0x00, 0x04, 0,          /* 18: bulk 1024 */
    6, 0x30, 15, 0, 0, 0,
    7, 5, 0x02, 2, 0x00, 0x02, 0,          /* 31: bulk 512 */
    9, 4, 0, 1, 4, 8, 6, 0x62, 0,
    7, 5, 0x83, 2, 0xFF, 0x07, 0,          /* 47: bulk 2047 */
    6, 0x30, 15, 5, 0, 0,
    7, 5, 0x04, 2, 0x01, 0x02, 0,          /* 60: bulk 513 */
    7, 5, 0x85, 3, 0x00, 0x04, 1,          /* 67: interrupt 1024 */
    7, 5, 0x86, 1, 0x00, 0x04, 1,          /* 74: iso 1024 */
    7, 5, 0x07, 2, 0x40, 0x00, 0,          /* 81: bulk 64 */
    1                                      /* 88: a descriptor of bLength 1 */
};

static void TestDropSuper(void)
{
    unsigned char c[sizeof(FitCfg) - 1 + 175];
    unsigned char saved[sizeof(c)];
    ULONG length = sizeof(c);

    memcpy(c, FitCfg, sizeof(FitCfg) - 1);
    memset(c + sizeof(FitCfg) - 1, 0, 175);
    c[88] = 175;
    c[89] = 0x24;
    c[2] = (unsigned char)length;
    c[3] = (unsigned char)(length >> 8);
    memcpy(saved, c, sizeof(c));

    EQ("drop: NULL", RdcuClAuDropSuperCompanions(NULL, length), 0);
    EQ("drop: short header", RdcuClAuDropSuperCompanions(c, 8), 0);
    EQ("drop: short header left intact", memcmp(c, saved, sizeof(c)), 0);
    EQ("drop: descriptor past end", RdcuClAuDropSuperCompanions(c, length - 1), 0);
    EQ("drop: truncated descriptor left intact", memcmp(c, saved, sizeof(c)), 0);
    c[88] = saved[88] = 1;
    EQ("drop: bLength below 2", RdcuClAuDropSuperCompanions(c, length), 0);
    EQ("drop: bad bLength left intact", memcmp(c, saved, sizeof(c)), 0);

    c[88] = saved[88] = 175;
    EQ("drop: both companions removed", RdcuClAuDropSuperCompanions(c, length), length - 12);
    EQ("drop: total length low byte rewritten", c[2], length - 12);
    EQ("drop: total length high byte rewritten", c[3], 0);
    EQ("drop: header before total length kept", memcmp(c, saved, 2), 0);
    EQ("drop: through first endpoint kept", memcmp(c + 4, saved + 4, 21), 0);
    EQ("drop: between companions kept", memcmp(c + 25, saved + 31, 23), 0);
    EQ("drop: everything after second companion kept",
       memcmp(c + 48, saved + 60, length - 60), 0);
}

static void TestFitHigh(void)
{
    unsigned char c[sizeof(FitCfg)];
    unsigned char d[sizeof(FitCfg)];
    unsigned long i;
    int same = 1;

    memcpy(c, FitCfg, sizeof(c));
    EQ("fit: three bulk endpoints changed", RdcuClAuFitHighBulk(c, sizeof(c)), 3);
    EQ("fit: bulk 1024 to 512 low", c[22], 0x00);
    EQ("fit: bulk 1024 to 512 high", c[23], 0x02);
    EQ("fit: bulk 2047 to 512 low", c[51], 0x00);
    EQ("fit: bulk 2047 to 512 high", c[52], 0x02);
    EQ("fit: bulk 513 to 512 low", c[64], 0x00);
    EQ("fit: bulk 513 to 512 high", c[65], 0x02);
    for (i = 0; i < sizeof(c); i++) {
        if (i == 22 || i == 23 || i == 51 || i == 52 || i == 64 || i == 65) {
            continue;
        }
        if (c[i] != FitCfg[i]) {
            same = 0;
        }
    }
    EQ("fit: every other byte kept (companions, interrupt, iso, 512, 64)", same, 1);
    EQ("fit: a fitted configuration again changes nothing", RdcuClAuFitHighBulk(c, sizeof(c)), 0);
    EQ("fit: the fitted configuration reads High Speed without its companions",
       RdcuClAuSpeedOf(c, 25), RDCUCL_SPEED_HIGH);

    /* the walk stops at a descriptor it refuses: nothing after it changed */
    memcpy(d, FitCfg, sizeof(d));
    d[31] = 6;                              /* the bulk 512 made a 6-byte endpoint */
    EQ("fit: stops at a refused endpoint", RdcuClAuFitHighBulk(d, sizeof(d)), 1);
    EQ("fit: before the fault changed", d[23], 0x02);
    EQ("fit: after the fault kept", d[52], 0x07);

    memcpy(d, FitCfg, sizeof(d));
    EQ("fit: cut before the first endpoint", RdcuClAuFitHighBulk(d, 18), 0);
    EQ("fit: cut endpoint not written", d[23], 0x04);
    EQ("fit: NULL", RdcuClAuFitHighBulk(NULL, 89), 0);
    d[1] = 4;
    EQ("fit: not a configuration", RdcuClAuFitHighBulk(d, sizeof(d)), 0);
    EQ("fit: not a configuration, nothing written", d[23], 0x04);
}

/* ------------------------------------------------------------------ */
/* Streams: the mapping                                               */
/* ------------------------------------------------------------------ */

static void TestStreams(void)
{
    /* the limit */
    EQ("limit: 32 and 31", RdcuClAuStreamsLimit(32, 31), 31);
    EQ("limit: 65536 and 65536", RdcuClAuStreamsLimit(65536UL, 65536UL), 31);
    EQ("limit: 16 and 31", RdcuClAuStreamsLimit(16, 31), 16);
    EQ("limit: 48 and 48", RdcuClAuStreamsLimit(48, 48), 31);
    EQ("limit: 32 and 8", RdcuClAuStreamsLimit(32, 8), 8);
    EQ("limit: endpoint 0", RdcuClAuStreamsLimit(0, 31), 0);
    EQ("limit: bus 0", RdcuClAuStreamsLimit(32, 0), 0);

    /* every row of record 0002, section 9, both ways */
    EQ("decl to win", RdcuClAuDeclToWin(RDCUCL_STREAMS_CLIENT_RECOVERS), RDCUCL_AU_WS_F_CLIENT_RECOVERS);
    EQ("decl to win: none", RdcuClAuDeclToWin(0), 0);
    EQ("decl to win: HC_FLAGGED is not a declaration", RdcuClAuDeclToWin(RDCUCL_STREAMS_HC_FLAGGED), 0);
    EQ("decl to win: unknown bits dropped", RdcuClAuDeclToWin(0xFFFFFFFFUL), RDCUCL_AU_WS_F_CLIENT_RECOVERS);
    EQ("decl to contract", RdcuClAuDeclToContract(RDCUCL_AU_WS_F_CLIENT_RECOVERS), RDCUCL_STREAMS_CLIENT_RECOVERS);
    EQ("decl to contract: the bus half dropped", RdcuClAuDeclToContract(RDCUCL_AU_WS_F_HC_FLAGGED | RDCUCL_AU_WS_F_ACK_CONTRACT), 0);
    EQ("answer to contract: flagged", RdcuClAuAnswerToContract(RDCUCL_AU_WS_F_HC_FLAGGED), RDCUCL_STREAMS_HC_FLAGGED);
    EQ("answer to contract: ack is not flagged", RdcuClAuAnswerToContract(RDCUCL_AU_WS_F_ACK_CONTRACT), 0);
    EQ("answer to contract: client bit not flagged", RdcuClAuAnswerToContract(RDCUCL_AU_WS_F_CLIENT_RECOVERS), 0);
    EQ("answer to contract: both", RdcuClAuAnswerToContract(0xFFFFFFFFUL), RDCUCL_STREAMS_HC_FLAGGED);
    EQ("answer to win", RdcuClAuAnswerToWin(RDCUCL_STREAMS_HC_FLAGGED), RDCUCL_AU_WS_F_HC_FLAGGED);
    EQ("answer to win: declaration is not flagged", RdcuClAuAnswerToWin(RDCUCL_STREAMS_CLIENT_RECOVERS), 0);
    EQ("answer to win: never ack", RdcuClAuAnswerToWin(0xFFFFFFFFUL), RDCUCL_AU_WS_F_HC_FLAGGED);
    EQ("acked", RdcuClAuAcked(RDCUCL_AU_WS_F_ACK_CONTRACT), 1);
    EQ("acked: flagged alone is no ack", RdcuClAuAcked(RDCUCL_AU_WS_F_HC_FLAGGED), 0);
    EQ("acked: contract value 2 is no ack", RdcuClAuAcked(RDCUCL_STREAMS_HC_FLAGGED), 0);
    EQ("acked: none", RdcuClAuAcked(0), 0);

    EQ("status: success", RdcuClAuStreamsStatus(0), RDCUCL_OK);
    EQ("status: no controller", RdcuClAuStreamsStatus(1), RDCUCL_E_NOT_SUPPLIED);
    EQ("status: no endpoint", RdcuClAuStreamsStatus(2), RDCUCL_E_NOT_SUPPLIED);
    EQ("status: invalid pipe", RdcuClAuStreamsStatus(3), RDCUCL_E_PARAM);
    EQ("status: invalid request", RdcuClAuStreamsStatus(4), RDCUCL_E_PARAM);
    EQ("status: already open", RdcuClAuStreamsStatus(5), RDCUCL_E_BUSY);
    EQ("status: not open", RdcuClAuStreamsStatus(6), RDCUCL_E_PARAM);
    EQ("status: no resources", RdcuClAuStreamsStatus(7), RDCUCL_E_NOMEM);
    EQ("status: failed", RdcuClAuStreamsStatus(8), RDCUCL_E_FAILED);
    EQ("status: unknown", RdcuClAuStreamsStatus(9), RDCUCL_E_FAILED);
}

/* ------------------------------------------------------------------ */
/* Streams through the bus (record 0031, section 16)                  */
/* ------------------------------------------------------------------ */

static unsigned long Le32(const unsigned char *at)
{
    return (unsigned long)at[0] | ((unsigned long)at[1] << 8) | ((unsigned long)at[2] << 16) |
           ((unsigned long)at[3] << 24);
}

static void SetLe32(unsigned char *at, unsigned long v)
{
    at[0] = (unsigned char)(v & 0xFF);
    at[1] = (unsigned char)((v >> 8) & 0xFF);
    at[2] = (unsigned char)((v >> 16) & 0xFF);
    at[3] = (unsigned char)((v >> 24) & 0xFF);
}

/* The layouts as rdc-usb-windows record 0011, sections 3.1 and 5.2, and
   its rdcu_hcd_urb.c checks give them: the test's own table. */
static void TestStreamNumbers(void)
{
    EQ("sext: ioctl", RDCUCL_AU_IOCTL_STREAMS_EXT, (0x22UL << 16) | (0xF9DUL << 2) | 3UL);
    EQ("sext: signature RDCX", RDCUCL_AU_SEXT_SIGNATURE, 0x58434452UL);
    EQ("sext: version", RDCUCL_AU_SEXT_VERSION, 1);
    EQ("sext: ops", RDCUCL_AU_SEXT_OP_QUERY * 100 + RDCUCL_AU_SEXT_OP_DECLARE * 10 + RDCUCL_AU_SEXT_OP_READ, 123);
    EQ("sext: size 32", RdcuClAuSextBytes(4), 0x24);
    EQ("sext: size 64", RdcuClAuSextBytes(8), 0x28);
    EQ("sext: size other", RdcuClAuSextBytes(2), 0);
    EQ("sext: handle", RDCUCL_AU_SEXT_AT_HANDLE, 0x10);
    EQ("sext: flags 32", RDCUCL_AU_SEXT_AT_FLAGS(4), 0x14);
    EQ("sext: status 32", RDCUCL_AU_SEXT_AT_STATUS(4), 0x18);
    EQ("sext: streams 32", RDCUCL_AU_SEXT_AT_STREAMS(4), 0x1C);
    EQ("sext: reserved 32 ends at the size", RDCUCL_AU_SEXT_AT_RESERVED(4) + 4, 0x24);
    EQ("sext: flags 64", RDCUCL_AU_SEXT_AT_FLAGS(8), 0x18);
    EQ("sext: status 64", RDCUCL_AU_SEXT_AT_STATUS(8), 0x1C);
    EQ("sext: streams 64", RDCUCL_AU_SEXT_AT_STREAMS(8), 0x20);
    EQ("sext: reserved 64 ends at the size", RDCUCL_AU_SEXT_AT_RESERVED(8) + 4, 0x28);
    EQ("v1: contract", RDCUCL_AU_V1_CONTRACT, 0x602);
    EQ("v1: size 32", RDCUCL_AU_V1_BYTES_32, 0x58);
    EQ("v1: size 64", RDCUCL_AU_V1_BYTES_64, 0x98);
    EQ("v1: contract 32/64", RDCUCL_AU_V1_AT_CONTRACT_32 * 0x100 + RDCUCL_AU_V1_AT_CONTRACT_64, 0x1020);
    EQ("v1: bus context 32/64", RDCUCL_AU_V1_AT_BUSCTX_32 * 0x100 + RDCUCL_AU_V1_AT_BUSCTX_64, 0x1428);
    EQ("v1: device 32/64", RDCUCL_AU_V1_AT_DEVICE_32 * 0x100 + RDCUCL_AU_V1_AT_DEVICE_64, 0x1830);
    EQ("v1: tag 32/64", RDCUCL_AU_V1_AT_TAG_32 * 0x100 + RDCUCL_AU_V1_AT_TAG_64, 0x1C38);
    EQ("v1: handle 32/64", RDCUCL_AU_V1_AT_HANDLE_32 * 0x100 + RDCUCL_AU_V1_AT_HANDLE_64, 0x2040);
    EQ("v1: unregister 32/64", RDCUCL_AU_V1_AT_UNREGISTER_32 * 0x100 + RDCUCL_AU_V1_AT_UNREGISTER_64, 0x4068);
    EQ("cap: ioctl", RDCUCL_AU_IOCTL_CAPABILITY, (0x49UL << 16) | (0x412UL << 2) | 3UL);
    EQ("cap: version", RDCUCL_AU_CAP_VERSION, 1);
    EQ("cap: size 32/64", RDCUCL_AU_CAP_BYTES_32 * 0x100 + RDCUCL_AU_CAP_BYTES_64, 0x2028);
    EQ("cap: context 32/64", RDCUCL_AU_CAP_AT_CONTEXT_32 * 0x100 + RDCUCL_AU_CAP_AT_CONTEXT_64, 0x0408);
    EQ("cap: guid 32/64", RDCUCL_AU_CAP_AT_GUID_32 * 0x100 + RDCUCL_AU_CAP_AT_GUID_64, 0x0810);
    EQ("cap: outlen 32/64", RDCUCL_AU_CAP_AT_OUTLEN_32 * 0x100 + RDCUCL_AU_CAP_AT_OUTLEN_64, 0x1820);
    EQ("cap: result 32/64", RDCUCL_AU_CAP_AT_RESULT_32 * 0x100 + RDCUCL_AU_CAP_AT_RESULT_64, 0x1C24);
    EQ("open: fn", RDCUCL_AU_FN_OPEN_STATIC_STREAMS, 0x35);
    EQ("close: fn", RDCUCL_AU_FN_CLOSE_STATIC_STREAMS, 0x36);
    EQ("open: size 32/64", RDCUCL_AU_OPEN_BYTES_32 * 0x100 + RDCUCL_AU_OPEN_BYTES_64, 0x2030);
    EQ("open: pipe 32/64", RDCUCL_AU_OPEN_AT_PIPE_32 * 0x100 + RDCUCL_AU_OPEN_AT_PIPE_64, 0x1018);
    EQ("open: count 32/64", RDCUCL_AU_OPEN_AT_COUNT_32 * 0x100 + RDCUCL_AU_OPEN_AT_COUNT_64, 0x1420);
    EQ("open: streams 32/64", RDCUCL_AU_OPEN_AT_STREAMS_32 * 0x100 + RDCUCL_AU_OPEN_AT_STREAMS_64, 0x1C28);
    EQ("sinfo: version", RDCUCL_AU_SINFO_VERSION, 0x100);
    EQ("sinfo: size 32/64", RDCUCL_AU_SINFO_BYTES_32 * 0x100 + RDCUCL_AU_SINFO_BYTES_64, 0x1018);
    EQ("sinfo: id 32/64", RDCUCL_AU_SINFO_AT_ID_32 * 0x100 + RDCUCL_AU_SINFO_AT_ID_64, 0x0408);
}

/* A bus's answer written over a filled request, as the windows side of
   the extension writes one: Version, Flags' bus half (the client's
   kept), Status and Streams. */
static void Answer(unsigned char *b, unsigned long w, unsigned long version, unsigned long busflags,
                   unsigned long status, unsigned long streams)
{
    SetLe32(b + 4, version);
    SetLe32(b + 0x10 + w, (Le32(b + 0x10 + w) & 0xFFFFUL) | busflags);
    SetLe32(b + 0x14 + w, status);
    SetLe32(b + 0x18 + w, streams);
}

static void TestSext(void)
{
    unsigned char b[0x30];
    RDCUCL_AU_SEXT a;
    unsigned long w;
    unsigned long i;
    int zero;

    for (w = 4; w <= 8; w += 4) {
        memset(b, 0xEE, sizeof(b));
        EQ("fill: query answers the handle's offset", RdcuClAuSextFill(b, sizeof(b), w, 1, RDCUCL_STREAMS_CLIENT_RECOVERS), 0x10);
        EQ("fill: signature", Le32(b), 0x58434452UL);
        EQ("fill: version", Le32(b + 4), 1);
        EQ("fill: size", Le32(b + 8), w == 4 ? 0x24 : 0x28);
        EQ("fill: op", Le32(b + 12), 1);
        zero = 1;
        for (i = 0; i < w; i++) {
            if (b[0x10 + i] != 0) {
                zero = 0;
            }
        }
        EQ("fill: handle zeroed", zero, 1);
        EQ("fill: query sends no declaration", Le32(b + 0x10 + w), 0);
        EQ("fill: status unanswered", Le32(b + 0x14 + w), 0xFFFFFFFFUL);
        EQ("fill: streams 0", Le32(b + 0x18 + w), 0);
        EQ("fill: reserved 0", Le32(b + 0x1C + w), 0);
        EQ("fill: nothing past the size", b[w == 4 ? 0x24 : 0x28], 0xEE);
        EQ("fill: declare", RdcuClAuSextFill(b, sizeof(b), w, 2, RDCUCL_STREAMS_CLIENT_RECOVERS), 0x10);
        EQ("fill: declare's flag, the client's half alone", Le32(b + 0x10 + w), 1);
        EQ("fill: declare with nothing declared", RdcuClAuSextFill(b, sizeof(b), w, 2, 0), 0x10);
        EQ("fill: declare 0", Le32(b + 0x10 + w), 0);
        EQ("fill: declare drops an unknown bit", RdcuClAuSextFill(b, sizeof(b), w, 2, RDCUCL_STREAMS_HC_FLAGGED | 0x100), 0x10);
        EQ("fill: no bit but the declaration", Le32(b + 0x10 + w), 0);
        EQ("fill: read sends no declaration", RdcuClAuSextFill(b, sizeof(b), w, 3, RDCUCL_STREAMS_CLIENT_RECOVERS), 0x10);
        EQ("fill: read flags 0", Le32(b + 0x10 + w), 0);
        EQ("fill: short buffer", RdcuClAuSextFill(b, w == 4 ? 0x23 : 0x27, w, 1, 0), 0);
        EQ("fill: op 0", RdcuClAuSextFill(b, sizeof(b), w, 0, 0), 0);
        EQ("fill: op 4", RdcuClAuSextFill(b, sizeof(b), w, 4, 0), 0);

        /* QUERY: answered, with the flag */
        (void)RdcuClAuSextFill(b, sizeof(b), w, 1, 0);
        Answer(b, w, 1, 0x00020000UL, 0, 16);
        EQ("read: query ok", RdcuClAuSextRead(b, sizeof(b), w, 1, 0, &a), RDCUCL_OK);
        EQ("read: query present", a.Present, 1);
        EQ("read: query status", a.Status, RDCUCL_OK);
        EQ("read: query flag", a.HcFlags, RDCUCL_STREAMS_HC_FLAGGED);
        EQ("read: query streams", a.Streams, 16);
        EQ("read: query not acked", a.Acked, 0);
        EQ("read: query version", a.Version, 1);
        /* QUERY: the acknowledgment's bit is no flag */
        (void)RdcuClAuSextFill(b, sizeof(b), w, 1, 0);
        Answer(b, w, 1, 0x00010000UL, 0, 31);
        EQ("read: query, ack bit not a flag", RdcuClAuSextRead(b, sizeof(b), w, 1, 0, &a), RDCUCL_OK);
        EQ("read: query flag 0", a.HcFlags, 0);
        EQ("read: query acked 0", a.Acked, 0);
        /* a bus without it */
        (void)RdcuClAuSextFill(b, sizeof(b), w, 1, 0);
        EQ("read: not supported", RdcuClAuSextRead(b, sizeof(b), w, 1, 0xC00000BBUL, &a), RDCUCL_E_NOT_SUPPLIED);
        EQ("read: not supported absent", a.Present, 0);
        EQ("read: invalid request", RdcuClAuSextRead(b, sizeof(b), w, 1, 0xC0000010UL, &a), RDCUCL_E_NOT_SUPPLIED);
        EQ("read: invalid request absent", a.Present, 0);
        /* a stack that succeeded it with nothing written */
        EQ("read: unanswered", RdcuClAuSextRead(b, sizeof(b), w, 1, 0, &a), RDCUCL_E_NOT_SUPPLIED);
        EQ("read: unanswered absent", a.Present, 0);
        EQ("read: unanswered streams", a.Streams, 0);
        /* the windows side's refusal of a bad request */
        (void)RdcuClAuSextFill(b, sizeof(b), w, 1, 0);
        Answer(b, w, 1, 0, 4, 0);
        EQ("read: invalid request answered", RdcuClAuSextRead(b, sizeof(b), w, 1, 0xC000000DUL, &a), RDCUCL_E_PARAM);
        EQ("read: invalid request present", a.Present, 1);
        /* a version the client does not know */
        (void)RdcuClAuSextFill(b, sizeof(b), w, 1, 0);
        Answer(b, w, 2, 0, 0, 8);
        EQ("read: version 2", RdcuClAuSextRead(b, sizeof(b), w, 1, 0, &a), RDCUCL_E_FAILED);
        EQ("read: version 2 streams", a.Streams, 0);
        (void)RdcuClAuSextFill(b, sizeof(b), w, 1, 0);
        Answer(b, w, 0, 0, 0, 8);
        EQ("read: version 0", RdcuClAuSextRead(b, sizeof(b), w, 1, 0, &a), RDCUCL_E_FAILED);
        /* Status success, the IRP not */
        (void)RdcuClAuSextFill(b, sizeof(b), w, 1, 0);
        Answer(b, w, 1, 0, 0, 8);
        EQ("read: irp failed, status success", RdcuClAuSextRead(b, sizeof(b), w, 1, 0xC0000001UL, &a), RDCUCL_E_FAILED);

        /* DECLARE: the flag on its answers, refusals included */
        (void)RdcuClAuSextFill(b, sizeof(b), w, 2, RDCUCL_STREAMS_CLIENT_RECOVERS);
        Answer(b, w, 1, 0x00020000UL, 0, 0);
        EQ("read: declare ok", RdcuClAuSextRead(b, sizeof(b), w, 2, 0, &a), RDCUCL_OK);
        EQ("read: declare flag", a.HcFlags, RDCUCL_STREAMS_HC_FLAGGED);
        EQ("read: declare not acked", a.Acked, 0);
        (void)RdcuClAuSextFill(b, sizeof(b), w, 2, RDCUCL_STREAMS_CLIENT_RECOVERS);
        Answer(b, w, 1, 0x00020000UL, 5, 0);
        EQ("read: declare already open", RdcuClAuSextRead(b, sizeof(b), w, 2, 0x80000011UL, &a), RDCUCL_E_BUSY);
        EQ("read: declare refused, flag kept", a.HcFlags, RDCUCL_STREAMS_HC_FLAGGED);
        (void)RdcuClAuSextFill(b, sizeof(b), w, 2, RDCUCL_STREAMS_CLIENT_RECOVERS);
        Answer(b, w, 1, 0, 3, 0);
        EQ("read: declare invalid pipe", RdcuClAuSextRead(b, sizeof(b), w, 2, 0xC000000DUL, &a), RDCUCL_E_PARAM);
        (void)RdcuClAuSextFill(b, sizeof(b), w, 2, RDCUCL_STREAMS_CLIENT_RECOVERS);
        Answer(b, w, 1, 0, 8, 0);
        EQ("read: declare gone", RdcuClAuSextRead(b, sizeof(b), w, 2, 0xC000000EUL, &a), RDCUCL_E_GONE);

        /* READ: the acknowledgment on success alone, never the flag */
        (void)RdcuClAuSextFill(b, sizeof(b), w, 3, 0);
        Answer(b, w, 1, 0x00010000UL, 0, 8);
        EQ("read: read ok", RdcuClAuSextRead(b, sizeof(b), w, 3, 0, &a), RDCUCL_OK);
        EQ("read: read acked", a.Acked, 1);
        EQ("read: read streams", a.Streams, 8);
        EQ("read: read no flag", a.HcFlags, 0);
        (void)RdcuClAuSextFill(b, sizeof(b), w, 3, 0);
        Answer(b, w, 1, 0x00020000UL, 0, 8);
        EQ("read: read, flag not an ack", RdcuClAuSextRead(b, sizeof(b), w, 3, 0, &a), RDCUCL_OK);
        EQ("read: read flag not acked", a.Acked, 0);
        EQ("read: read flag not read", a.HcFlags, 0);
        (void)RdcuClAuSextFill(b, sizeof(b), w, 3, 0);
        Answer(b, w, 1, 0x00010000UL, 6, 0);
        EQ("read: read not open", RdcuClAuSextRead(b, sizeof(b), w, 3, 0xC000000DUL, &a), RDCUCL_E_PARAM);
        EQ("read: read refused not acked", a.Acked, 0);

        EQ("read: short", RdcuClAuSextRead(b, w == 4 ? 0x23 : 0x27, w, 1, 0, &a), RDCUCL_E_PARAM);
        EQ("read: short absent", a.Present, 0);
        EQ("read: bad op", RdcuClAuSextRead(b, sizeof(b), w, 7, 0, &a), RDCUCL_E_PARAM);
        EQ("read: bad width", RdcuClAuSextRead(b, sizeof(b), 2, 1, 0, &a), RDCUCL_E_PARAM);
        EQ("read: no answer struct", RdcuClAuSextRead(b, sizeof(b), w, 1, 0, 0), RDCUCL_E_PARAM);
    }
}

static void TestCapOpen(void)
{
    static const unsigned char out[2] = { 0x1F, 0x00 };
    static const unsigned char big[2] = { 0x00, 0x01 };

    EQ("cap: 31", RdcuClAuCapRead(0, 2, out), 31);
    EQ("cap: 256", RdcuClAuCapRead(0, 2, big), 256);
    EQ("cap: not supported", RdcuClAuCapRead(0xC00000BBUL, 2, out), 0);
    EQ("cap: result 0", RdcuClAuCapRead(0, 0, out), 0);
    EQ("cap: result 4", RdcuClAuCapRead(0, 4, out), 0);
    EQ("cap: no buffer", RdcuClAuCapRead(0, 2, 0), 0);
    EQ("cap: busy warning", RdcuClAuCapRead(0x80000011UL, 2, out), 0);
    EQ("entry: 1st", RdcuClAuOpenEntry(0, 1, 1), RDCUCL_OK);
    EQ("entry: 31st", RdcuClAuOpenEntry(30, 31, 1), RDCUCL_OK);
    EQ("entry: 32nd", RdcuClAuOpenEntry(31, 32, 1), RDCUCL_E_IO);
    EQ("entry: out of order", RdcuClAuOpenEntry(1, 1, 1), RDCUCL_E_IO);
    EQ("entry: id 0", RdcuClAuOpenEntry(0, 0, 1), RDCUCL_E_IO);
    EQ("entry: no handle", RdcuClAuOpenEntry(2, 3, 0), RDCUCL_E_IO);
}

#include "rdcunopt.h"
RDCU_TEST_MAIN_VOID(rdcuclwtBody)
{
    TestNumbers();
    TestMap();
    TestControl();
    TestPipeInit();
    TestAdmit();
    TestBulk();
    TestIso();
    TestDescriptors();
    TestSpeed();
    TestDropSuper();
    TestFitHigh();
    TestStreams();
    TestStreamNumbers();
    TestSext();
    TestCapOpen();
    printf("rdcuclwt: %lu checks, %lu failures\n", Checks, Failures);
    return Failures == 0 ? 0 : 1;
}
