/* usbdi.h - the URBs the game pad driver sends, for its host test
 * (rdcupdwt.c): field names and function codes of the published USBDI
 * interface, the layout not Windows'.
 *
 * Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
 * SPDX-License-Identifier: GPL-2.0-or-later
 */
#ifndef PADWDM_USBDI_H
#define PADWDM_USBDI_H
typedef PVOID USBD_PIPE_HANDLE, USBD_CONFIGURATION_HANDLE;
#define USBD_SUCCESS(s) ((LONG)(s) >= 0)
#define URB_FUNCTION_SELECT_CONFIGURATION 0
#define URB_FUNCTION_ABORT_PIPE 2
#define URB_FUNCTION_BULK_OR_INTERRUPT_TRANSFER 9
#define URB_FUNCTION_GET_DESCRIPTOR_FROM_DEVICE 11
#define URB_FUNCTION_VENDOR_INTERFACE 24
#define USBD_TRANSFER_DIRECTION_OUT 0
#define USBD_TRANSFER_DIRECTION_IN 1
#define USBD_SHORT_TRANSFER_OK 2
#define USB_DEVICE_DESCRIPTOR_TYPE 1
#define USB_CONFIGURATION_DESCRIPTOR_TYPE 2
typedef struct { USHORT Length, Function; LONG Status; } URB_HEADER;
typedef struct {
    UCHAR bLength, bDescriptorType;
    USHORT bcdUSB;
    UCHAR bDeviceClass, bDeviceSubClass, bDeviceProtocol, bMaxPacketSize0;
    USHORT idVendor, idProduct, bcdDevice;
    UCHAR iManufacturer, iProduct, iSerialNumber, bNumConfigurations;
} USB_DEVICE_DESCRIPTOR;
typedef struct { UCHAR bLength; } *PUSB_CONFIGURATION_DESCRIPTOR;
typedef struct { UCHAR EndpointAddress; ULONG MaximumTransferSize; USBD_PIPE_HANDLE PipeHandle; } USBD_PIPE_INFORMATION;
typedef struct {
    USHORT Length;
    UCHAR InterfaceNumber, AlternateSetting;
    ULONG NumberOfPipes;
    USBD_PIPE_INFORMATION Pipes[1];
} USBD_INTERFACE_INFORMATION, *PUSBD_INTERFACE_INFORMATION;
struct _URB_CONTROL_DESCRIPTOR_REQUEST { URB_HEADER Hdr; PVOID TransferBuffer; ULONG TransferBufferLength; UCHAR DescriptorType; };
struct _URB_PIPE_REQUEST { URB_HEADER Hdr; USBD_PIPE_HANDLE PipeHandle; };
struct _URB_SELECT_CONFIGURATION { URB_HEADER Hdr; PUSB_CONFIGURATION_DESCRIPTOR ConfigurationDescriptor;
    USBD_CONFIGURATION_HANDLE ConfigurationHandle; USBD_INTERFACE_INFORMATION Interface; };
struct _URB_BULK_OR_INTERRUPT_TRANSFER { URB_HEADER Hdr; USBD_PIPE_HANDLE PipeHandle; ULONG TransferFlags, TransferBufferLength; PVOID TransferBuffer; };
struct _URB_CONTROL_VENDOR_OR_CLASS_REQUEST { URB_HEADER Hdr; ULONG TransferFlags, TransferBufferLength; PVOID TransferBuffer;
    UCHAR Request; USHORT Value, Index; };
typedef struct _URB { URB_HEADER UrbHeader; } URB, *PURB;
#endif
