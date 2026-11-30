/* SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (C) 2026 Yeo Kheng Meng
 * Original USB MIDI 1.0 codec/descriptor core; USB-IF MIDI 1.0 sections 4,6.
 * rdcumdco.h, the MIDI 1.0 core's pure part (design record 0020, section 2).
 */
#ifndef RDCUMDCO_H
#define RDCUMDCO_H
#ifdef __cplusplus
extern "C" {
#endif
typedef struct RDCUMD_ENCODER {
    unsigned char Cable, Running, Status, Need, Count, Sysex, Data[3];
} RDCUMD_ENCODER;
/* One state per cable. Feed returns 1 packet, 0 buffered, -1 invalid byte.
 * Caller supplies four output bytes. Realtime does not disturb pending data.
 * Reset drops incomplete messages, e.g. when closing a stream. No allocation.
 */
int RdcuMdEncoderInit(RDCUMD_ENCODER *s, unsigned int cable);
int RdcuMdEncodeByte(RDCUMD_ENCODER *s, unsigned char byte, unsigned char packet[4]);
/* Stateless packet decoding, including CIN F raw single-byte mode. Returns
 * payload bytes 1..3, or 0 for reserved/malformed/header/cable input. The
 * allowedCables bitmask is endpoint-specific. Padding is not delivered.
 */
unsigned int RdcuMdDecodePacket(const unsigned char *packet, unsigned int length,
                           unsigned int allowedCables, unsigned char data[3]);

#define RDCUMD_MAX_ENDPOINTS 30
typedef struct RDCUMD_ENDPOINT {
    unsigned char Address;    /* bEndpointAddress */
    unsigned char Type;       /* 2 bulk, 3 interrupt */
    unsigned char Interval;   /* bInterval as declared */
    unsigned char Cables;     /* bNumEmbMIDIJack, 1..16 */
    unsigned char Jack[16];   /* baAssocJackID per cable */
    unsigned char Name[16];   /* iJack string index per cable, 0 = none */
    unsigned short MaxPacket; /* wMaxPacketSize bits 10..0 */
} RDCUMD_ENDPOINT;
typedef struct RDCUMD_INTERFACE {
    unsigned char Number, Alternate, Count, Declared;
    RDCUMD_ENDPOINT Endpoint[RDCUMD_MAX_ENDPOINTS];
} RDCUMD_INTERFACE;
/* Parse one MIDIStreaming interface/alternate (class 01, subclass 03, MS
 * header bcdMSC 1.00) inside a bounded configuration blob. Every descriptor
 * boundary of the whole blob is validated. Inside the interface, as Linux's
 * snd_usbmidi_get_ms_info does, a data endpoint that is not bulk/interrupt
 * or lacks its class-specific MS endpoint descriptor is skipped, Element
 * and unknown class descriptors are skipped, and wTotalLength is recorded
 * but not enforced. At least one usable endpoint is required. Result is
 * zero on failure. No allocation, no Windows dependency.
 */
int RdcuMdParseInterface(const unsigned char *blob, unsigned int length,
                     unsigned int number, unsigned int alternate,
                     RDCUMD_INTERFACE *result);
/* Find the first MIDIStreaming interface in the blob and choose its
 * alternate: alternate 0 when it parses as MIDI 1.0, else the lowest one
 * that does (a MIDI 2.0 function keeps MIDI 1.0 on alternate 0 and its
 * bcdMSC 2.00 alternate fails the header check). Returns 0 when none.
 */
int RdcuMdFindInterface(const unsigned char *blob, unsigned int length,
                    RDCUMD_INTERFACE *result);

/* Ports: one per (endpoint, cable), in endpoint then cable order, up to
 * four data endpoints per direction and RDCUMD_MAX_PORTS per direction.
 */
#define RDCUMD_MAX_PORTS 32
#define RDCUMD_MAX_PIPES 4
typedef struct RDCUMD_PORT {
    unsigned char Pipe;   /* index into OutPipe/InPipe */
    unsigned char Cable;
    unsigned char Name;   /* iJack string index, 0 = none */
} RDCUMD_PORT;
typedef struct RDCUMD_PORTMAP {
    unsigned int Outputs, Inputs, OutPipes, InPipes;
    unsigned char OutPipe[RDCUMD_MAX_PIPES], InPipe[RDCUMD_MAX_PIPES]; /* endpoint index */
    RDCUMD_PORT Out[RDCUMD_MAX_PORTS], In[RDCUMD_MAX_PORTS];
} RDCUMD_PORTMAP;
/* Returns the number of filters, max(Outputs, Inputs); filter i pairs
 * output port i and input port i where each exists. 0 when no ports.
 */
unsigned int RdcuMdMapPorts(const RDCUMD_INTERFACE *iface, RDCUMD_PORTMAP *map);

/* Port name, UTF-16 code units, at most 31 plus NUL in out[32].
 * jack/product may be NULL or empty. With a jack name: the jack name alone
 * when it begins with the product name, else "product jack". Without one:
 * product, plus " MIDI n" (n = index+1) when several ports share it; with
 * no product string "USB MIDI" stands in for it. Then RDCUMD_NAME_MARK: the
 * name before it has 25 characters; one that does not fit first loses the
 * maker's name (maker, iManufacturer) from the product's front, then the
 * product is cut from its end, so the jack or " MIDI n" stays ("UM-ONE
 * (RDC)", "USB MIDI MIDI 4 (RDC)").
 * Returns the length.
 */
#define RDCUMD_NAME_MARK " (RDC)"   /* the suffix of these drivers' names (AGENTS.md, Names) */
unsigned int RdcuMdPortName(const unsigned short *product, unsigned int productLength,
                        const unsigned short *maker, unsigned int makerLength,
                        const unsigned short *jack, unsigned int jackLength,
                        int several, unsigned int index, unsigned short out[32]);
/* How many leading units of the product p (n) are the maker's name m (mn,
 * iManufacturer; NULL or empty: none): the most leading whole words of m
 * that p begins with (any case) and follows with a separator (space - ,
 * : ; _ /), and the separators after them; 0 when p does not begin with
 * m's first word, p is all a leading part of m (the product is the
 * maker's name), or no letter or digit of p would be left. RdcuMdPortName
 * takes it off the product's front only when the name does not fit. */
unsigned int RdcuMdMakerPrefix(const unsigned short *p, unsigned int n,
                           const unsigned short *m, unsigned int mn);
#ifdef __cplusplus
}
#endif
#endif
