/*
 * rdcuhcwl.c - the layouts, request codes and values that
 * src/basic/standin/hidclass/rdcuhcwm.h states by value, and the status
 * values of rdcuhcsp.h, held to the kit's own headers (ntddk.h,
 * hidport.h, hidclass.h; design record 0023, section 10). Compiled, not
 * run: each check is an array whose size is negative when the check
 * fails, so a wrong value stops the compile. Built by
 * scripts/test-hcwdm.ps1 with the WDK 7.1's kernel headers, for x86 and
 * for amd64.
 *
 * Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
 */

#include <ntddk.h>
#include <hidport.h>

#define RDCUHID_CONTRACT_ONLY
#include "rdcuhcwm.h"

#define SAME(Name, A, B) typedef char Name[((A) == (B)) ? 1 : -1]

SAME(code_device_desc, RDCUHC_IOCTL_DEVICE_DESC, IOCTL_HID_GET_DEVICE_DESCRIPTOR);
SAME(code_report_desc, RDCUHC_IOCTL_REPORT_DESC, IOCTL_HID_GET_REPORT_DESCRIPTOR);
SAME(code_read, RDCUHC_IOCTL_READ, IOCTL_HID_READ_REPORT);
SAME(code_write, RDCUHC_IOCTL_WRITE, IOCTL_HID_WRITE_REPORT);
SAME(code_attributes, RDCUHC_IOCTL_ATTRIBUTES, IOCTL_HID_GET_DEVICE_ATTRIBUTES);
SAME(code_set_feature, RDCUHC_IOCTL_SET_FEATURE, IOCTL_HID_SET_FEATURE);
SAME(code_get_feature, RDCUHC_IOCTL_GET_FEATURE, IOCTL_HID_GET_FEATURE);
SAME(revision, RDCUHC_REVISION, HID_REVISION);

SAME(reg_size, sizeof(RDCUHC_HIDREG), sizeof(HID_MINIDRIVER_REGISTRATION));
SAME(reg_revision, FIELD_OFFSET(RDCUHC_HIDREG, Revision), FIELD_OFFSET(HID_MINIDRIVER_REGISTRATION, Revision));
SAME(reg_driver, FIELD_OFFSET(RDCUHC_HIDREG, DriverObject), FIELD_OFFSET(HID_MINIDRIVER_REGISTRATION, DriverObject));
SAME(reg_path, FIELD_OFFSET(RDCUHC_HIDREG, RegistryPath), FIELD_OFFSET(HID_MINIDRIVER_REGISTRATION, RegistryPath));
SAME(reg_ext, FIELD_OFFSET(RDCUHC_HIDREG, DeviceExtensionSize), FIELD_OFFSET(HID_MINIDRIVER_REGISTRATION, DeviceExtensionSize));
SAME(reg_polled, FIELD_OFFSET(RDCUHC_HIDREG, DevicesArePolled), FIELD_OFFSET(HID_MINIDRIVER_REGISTRATION, DevicesArePolled));

SAME(ext_size, sizeof(RDCUHC_HIDEXT), sizeof(HID_DEVICE_EXTENSION));
SAME(ext_pdo, FIELD_OFFSET(RDCUHC_HIDEXT, PhysicalDeviceObject), FIELD_OFFSET(HID_DEVICE_EXTENSION, PhysicalDeviceObject));
SAME(ext_next, FIELD_OFFSET(RDCUHC_HIDEXT, NextDeviceObject), FIELD_OFFSET(HID_DEVICE_EXTENSION, NextDeviceObject));
SAME(ext_mini, FIELD_OFFSET(RDCUHC_HIDEXT, MiniDeviceExtension), FIELD_OFFSET(HID_DEVICE_EXTENSION, MiniDeviceExtension));

SAME(xfer_size, sizeof(RDCUHC_XFER), sizeof(HID_XFER_PACKET));
SAME(xfer_buffer, FIELD_OFFSET(RDCUHC_XFER, reportBuffer), FIELD_OFFSET(HID_XFER_PACKET, reportBuffer));
SAME(xfer_length, FIELD_OFFSET(RDCUHC_XFER, reportBufferLen), FIELD_OFFSET(HID_XFER_PACKET, reportBufferLen));
SAME(xfer_id, FIELD_OFFSET(RDCUHC_XFER, reportId), FIELD_OFFSET(HID_XFER_PACKET, reportId));

SAME(mn_start, RDCUHC_MN_START, IRP_MN_START_DEVICE);
SAME(mn_query_remove, RDCUHC_MN_QUERY_REMOVE, IRP_MN_QUERY_REMOVE_DEVICE);
SAME(mn_remove, RDCUHC_MN_REMOVE, IRP_MN_REMOVE_DEVICE);
SAME(mn_cancel_remove, RDCUHC_MN_CANCEL_REMOVE, IRP_MN_CANCEL_REMOVE_DEVICE);
SAME(mn_stop, RDCUHC_MN_STOP, IRP_MN_STOP_DEVICE);
SAME(mn_query_stop, RDCUHC_MN_QUERY_STOP, IRP_MN_QUERY_STOP_DEVICE);
SAME(mn_cancel_stop, RDCUHC_MN_CANCEL_STOP, IRP_MN_CANCEL_STOP_DEVICE);
SAME(mn_surprise, RDCUHC_MN_SURPRISE_REMOVAL, IRP_MN_SURPRISE_REMOVAL);

SAME(reg_binary, RDCUHC_REG_BINARY, REG_BINARY);
SAME(reg_dword, RDCUHC_REG_DWORD, REG_DWORD);

SAME(st_ok, RDCUHC_S_OK, STATUS_SUCCESS);
SAME(st_param, RDCUHC_E_PARAM, STATUS_INVALID_PARAMETER);
SAME(st_collision, RDCUHC_E_COLLISION, STATUS_OBJECT_NAME_COLLISION);
SAME(st_revision, RDCUHC_E_REVISION, STATUS_REVISION_MISMATCH);
SAME(st_memory, RDCUHC_E_NO_MEMORY, STATUS_INSUFFICIENT_RESOURCES);
SAME(st_data, RDCUHC_E_DEVICE_DATA, STATUS_DEVICE_DATA_ERROR);
SAME(st_connected, RDCUHC_E_NOT_CONNECTED, STATUS_DEVICE_NOT_CONNECTED);
SAME(st_timeout, RDCUHC_E_TIMEOUT, STATUS_IO_TIMEOUT);
SAME(st_supported, RDCUHC_E_NOT_SUPPORTED, STATUS_NOT_SUPPORTED);
SAME(st_cancelled, RDCUHC_E_CANCELLED, STATUS_CANCELLED);
SAME(st_state, RDCUHC_E_DEVICE_STATE, STATUS_INVALID_DEVICE_STATE);
