/* Optical MMC timeout and private IMMED qualification, record 0083. */

#ifndef RDCUOMC_H
#define RDCUOMC_H

#include "rdcutypes.h"

#define RDCU_OM_PDT             0x05
#define RDCU_OM_FORMAT_BYTES    12
#define RDCU_OM_ID_BYTES        28
#define RDCU_OM_CDB_BYTES       12

typedef enum {
    RdcuOmUnchanged, RdcuOmOrdinary, RdcuOmFlush, RdcuOmClose, RdcuOmBlank,
    RdcuOmFormat, RdcuOmCalibration, RdcuOmSetup, RdcuOmWrite, RdcuOmRead
} RDCU_OM_OPERATION;

typedef enum {
    RdcuOmNoImmed, RdcuOmSynchronous, RdcuOmImmediate, RdcuOmIndeterminate
} RDCU_OM_IMMED;

typedef struct {
    RDCU_OM_OPERATION Operation;
    RDCU_OM_IMMED Immed;
    ULONG Seconds;             /* zero leaves the ingress default in place */
    ULONG Ceiling;             /* active acknowledgement or command ceiling */
    ULONG SynchronousCeiling;  /* bound for an acknowledged background op */
    BOOLEAN Long;
    BOOLEAN TypeKnown;
    UCHAR Type;
} RDCU_OM_POLICY;

/* The mapped FORMAT snapshot covers the header and first descriptor.
   Context: any with accessible inputs. Locks: none required. */
void RdcuOmClassify(UCHAR pdt, const UCHAR *cdb, ULONG cdbLength, ULONG length,
                    ULONG seconds, const UCHAR *format, ULONG formatBytes,
                    RDCU_OM_POLICY *policy);

typedef enum {
    RdcuOmProbeTur, RdcuOmProbeSense, RdcuOmProbeDisc, RdcuOmProbeTrack,
    RdcuOmProbeCapacities, RdcuOmProbeEvent
} RDCU_OM_PROBE;

typedef enum {
    RdcuOmTerminalBlank, RdcuOmTerminalClose, RdcuOmTerminalForegroundFormat,
    RdcuOmTerminalBackgroundFormat, RdcuOmTerminalPersistence
} RDCU_OM_TERMINAL;

#define RDCU_OM_PROBE_BYTES 252

typedef struct {
    UCHAR Cdb[RDCU_OM_CDB_BYTES];
    UCHAR CdbLength;
    UCHAR Bytes;
    UCHAR Offset;
    UCHAR Mask;
    UCHAR Expected;
} RDCU_OM_PROBE_FORM;

typedef struct {
    UCHAR Identity[RDCU_OM_ID_BYTES]; /* INQUIRY bytes 8 through 35 */
    USHORT Profile;
    UCHAR CdbLength;
    UCHAR Cdb[RDCU_OM_CDB_BYTES];
    const UCHAR *Format;
    ULONG FormatLength;
    const RDCU_OM_PROBE *Probes;      /* ordered, followed through handback */
    ULONG ProbeCount;
    RDCU_OM_TERMINAL Terminal;
    const RDCU_OM_PROBE_FORM *Forms; /* exact probe CDB and qualified response field */
} RDCU_OM_QUALIFICATION;

/* Lookup does not write caller bytes. Identity is present only when all 28
   bytes were read. ProfileFresh means refreshed for the current medium and
   attachment. Context: any with accessible inputs. Locks: none required. */
const RDCU_OM_QUALIFICATION *RdcuOmLookup(const RDCU_OM_QUALIFICATION *rows,
    ULONG count, const UCHAR *identity, USHORT profile, BOOLEAN profileFresh,
    const UCHAR *cdb, ULONG cdbLength, const UCHAR *format, ULONG formatLength);

/* Shipping lookup. Context: any with accessible inputs. Locks: none. */
const RDCU_OM_QUALIFICATION *RdcuOmQualify(const UCHAR *identity, USHORT profile,
    BOOLEAN profileFresh, const UCHAR *cdb, ULONG cdbLength,
    const UCHAR *format, ULONG formatLength);

/* The row must independently distinguish shared capacity from a busy
   sibling. Context: any with accessible inputs. Locks: none required. */
BOOLEAN RdcuOmSharedLimit(const UCHAR *identity, USHORT profile);

/* These helpers operate on private copies or qualified replies.
   Context: any with accessible inputs. Locks: none required. */
BOOLEAN RdcuOmSetImmediate(UCHAR *cdb, ULONG length, UCHAR *format, ULONG bytes);
BOOLEAN RdcuOmProbeMatches(const RDCU_OM_PROBE_FORM *form, const UCHAR *reply, ULONG bytes);
BOOLEAN RdcuOmDeferredSense(const UCHAR *sense, ULONG bytes);
BOOLEAN RdcuOmInProgress(const UCHAR *sense, ULONG bytes, RDCU_OM_OPERATION operation);
BOOLEAN RdcuOmImmediateRefused(const UCHAR *cdb, ULONG length, const UCHAR *sense, ULONG bytes);

#endif
