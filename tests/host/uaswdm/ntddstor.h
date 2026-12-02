/* ntddstor.h - the storage property query for the host test of the UAS
 * WDM front end's small kernel (tests/host/uaswdm/wdm.h): the names
 * src/basic/uas/rdcuaspd.c reads, by their documented meaning; the layouts
 * are not Windows'.
 *
 * Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
 */
#ifndef UASWDM_NTDDSTOR_H
#define UASWDM_NTDDSTOR_H

#define IOCTL_STORAGE_QUERY_PROPERTY 0x002D1400UL

typedef enum { StorageDeviceProperty, StorageAdapterProperty } STORAGE_PROPERTY_ID;
typedef enum { PropertyStandardQuery, PropertyExistsQuery, PropertyMaskQuery } STORAGE_QUERY_TYPE;
typedef enum { BusTypeUnknown, BusTypeScsi, BusTypeAtapi, BusTypeAta, BusType1394, BusTypeSsa, BusTypeFibre,
               BusTypeUsb } STORAGE_BUS_TYPE;

typedef struct {
    STORAGE_PROPERTY_ID PropertyId;
    STORAGE_QUERY_TYPE QueryType;
    UCHAR AdditionalParameters[1];
} STORAGE_PROPERTY_QUERY, *PSTORAGE_PROPERTY_QUERY;

typedef struct { ULONG Version, Size; } STORAGE_DESCRIPTOR_HEADER;

typedef struct {
    ULONG Version, Size;
    UCHAR DeviceType, DeviceTypeModifier;
    BOOLEAN RemovableMedia, CommandQueueing;
    ULONG VendorIdOffset, ProductIdOffset, ProductRevisionOffset, SerialNumberOffset;
    STORAGE_BUS_TYPE BusType;
    ULONG RawPropertiesLength;
    UCHAR RawDeviceProperties[1];
} STORAGE_DEVICE_DESCRIPTOR, *PSTORAGE_DEVICE_DESCRIPTOR;

typedef struct {
    ULONG Version, Size, MaximumTransferLength, MaximumPhysicalPages, AlignmentMask;
    BOOLEAN AdapterUsesPio, AdapterScansDown, CommandQueueing, AcceleratedTransfer;
    UCHAR BusType;
    USHORT BusMajorVersion, BusMinorVersion;
} STORAGE_ADAPTER_DESCRIPTOR;

#endif
