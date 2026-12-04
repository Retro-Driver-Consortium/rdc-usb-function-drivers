#!/usr/bin/env python3
# check-midinf.py - the MIDI and audio installation files: the class set's
# src/class/midi/rdcumidi.inf and src/class/audio/rdcuaud.inf, and the
# manufacturer set's src/manufacturer/inf/rdcumidm.inf, now bound to
# rdcuaud.sys (design records 0020, sections 7.5 and 9.2, and 0050, section
# 15; roadmap questions 781, 1150, 1151 and 1210 to 1214), and the UAC1
# test INF's 98 SE audio setup (records 0015 and 0066).
#
#   python -B scripts/check-midinf.py               check the four INFs
#   python -B scripts/check-midinf.py --self-test   check them, then each
#                                                   altered copy, each of
#                                                   which must be caught
#
# What is held:
#   - each: ASCII with CRLF, no control byte other than TAB; every %key%
#     used is a key of [Strings];
#   - rdcumidi.inf: [Models] the class line USB\Class_01&SubClass_03&Prot_00
#     and the hand-picked id RDCUMIDI_BY_HAND, the decorated sections the
#     hand-picked id alone, and no audio-wide id in any model section, which
#     every USB speaker's function carries (question 781; record 0020,
#     section 9.2);
#   - rdcuaud.inf: [Models], [Models.NTx86.5.1] and [Models.NTamd64] the two
#     USB Audio 2.0 class lines, the 1.0 class line
#     USB\Class_01&SubClass_01&Prot_00 and the hand-picked id
#     RDCUAUD_BY_HAND; [Models.NTx86.6.0] and [Models.NTamd64.6.0] the two
#     2.0 lines and the hand-picked id alone, no 1.0 line;
#     [Models.NTx86.10.0] and [Models.NTamd64.10.0] the hand-picked id alone
#     (record 0050, sections 4.3 and 4.4);
#   - rdcuaud.inf: PortCls interface names and KS proxy metadata, plus the
#     Windows multimedia registration used by the NT installs;
#   - the three driver INFs: one no-clobber UMP default of zero in each
#     system's form, with each install referencing its settings section;
#   - no hardware id is named by two of the three INFs (record 0050, section
#     4.1);
#   - rdcumidm.inf: each row of [Models] a function's own id,
#     USB\VID_vvvv&PID_pppp&MI_nn, installed by RDCUAUD; the decorated
#     sections empty; its [Version] and [Manufacturer] rdcuaud.inf's; the
#     text from [SourceDisksNames] up to [Strings] rdcuaud.inf's, byte for
#     byte; its [Strings] rdcuaud.inf's but the class INF's model names,
#     with one name for each of its rows (questions 1151 and 1210).
#
#   - uac1wdm.inf: [UAC1] registers KS and WDMAudio through AlsoInstall,
#     with no Include or Needs in that section and no WDM_SYSAUDIO line
#     in any section (record 0066).
#
# Exit 0 when every check passes; 1 otherwise.
#
# Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.

import argparse
import os
import re
import sys

ROOT = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..")
MIDI_INF = os.path.join(ROOT, "src", "class", "midi", "rdcumidi.inf")
AUD_INF = os.path.join(ROOT, "src", "class", "audio", "rdcuaud.inf")
MAKER_INF = os.path.join(ROOT, "src", "manufacturer", "inf", "rdcumidm.inf")
UAC1_INF = os.path.join(ROOT, "src", "test", "audio", "uac1", "uac1wdm.inf")

MIDI_CLASS_LINE = "USB\\Class_01&SubClass_03&Prot_00"
MIDI_BY_HAND = "RDCUMIDI_BY_HAND"
MIDI_MODEL_SECTIONS = ("Models", "Models.NTx86.5.1", "Models.NTamd64")
AUD_IAD = "USB\\Class_01&SubClass_00&Prot_20"
AUD_AC20 = "USB\\Class_01&SubClass_01&Prot_20"
AUD_AC10 = "USB\\Class_01&SubClass_01&Prot_00"
AUD_UAC3 = ["USB\\Class_01&SubClass_%s&Prot_30" % s for s in ("00", "01", "20", "21", "22", "23", "24", "25", "26")]
AUD_BY_HAND = "RDCUAUD_BY_HAND"
AUD_MODEL_SECTIONS = ("Models", "Models.NTx86.5.1", "Models.NTx86.6.0",
                      "Models.NTamd64", "Models.NTamd64.6.0",
                      "Models.NTx86.10.0", "Models.NTamd64.10.0")
AUD_MANUFACTURER = "%Provider%=Models,NTx86.5.1,NTx86.6.0,NTamd64,NTamd64.6.0,NTx86.10.0,NTamd64.10.0"
AUD_CLASS_ONLY_STRINGS = ("Generic", "Generic3", "Generic10", "Manual")
FUNCTION_ID = re.compile(r"^USB\\VID_[0-9A-F]{4}&PID_[0-9A-F]{4}&MI_[0-9A-F]{2}$")
AUDIO_WIDE = re.compile(r"^USB\\Class_01(&SubClass_(?!03)[0-9A-Fa-f]{2}.*)?$", re.I)
KEY_RE = re.compile(r"%([^%\r\n]+)%")
AUDIO_INSTALLS = ("RDCUAUD", "RDCUAUD.NT", "RDCUAUDXP.NT", "RDCUAUD.NTamd64")
MIDI_INSTALLS = ("RDCUMIDI", "RDCUMIDI.NT", "RDCUMIDI.NTamd64")
UMP_DEFAULTS = {
    "Settings9x": "HKR,,RdcUsbMidiUmp,0x00000003,00,00,00,00",
    "SettingsNT": "HKR,,RdcUsbMidiUmp,0x00010003,0",
}
UMP_REG_ROW = re.compile(r'^[^,]*,[^,]*,\s*"?RdcUsbMidiUmp"?\s*(?:,|$)', re.I)


def text_checks(data, label, want):
    for i, b in enumerate(data):
        if b >= 0x80:
            want(False, "%s: byte 0x%02x at %d is not ASCII" % (label, b, i))
            return
        if b == 0x0D and (i + 1 >= len(data) or data[i + 1] != 0x0A):
            want(False, "%s: CR not followed by LF at %d" % (label, i))
            return
        if b == 0x0A and (i == 0 or data[i - 1] != 0x0D):
            want(False, "%s: LF without CR at %d" % (label, i))
            return
        if b < 0x20 and b not in (0x09, 0x0D, 0x0A):
            want(False, "%s: control byte 0x%02x at %d" % (label, b, i))
            return
    want(True, "")


def sections(text):
    """{name (lowercased): [lines without comments or blank lines]} and the
    order. Section names are read case-insensitively and repeated sections
    merged, as Windows reads them; a name seen twice (in any casing) is
    marked."""
    out, order, cur = {}, [], None
    for raw in text.split("\r\n"):
        line = raw.split(";", 1)[0].strip() if not raw.lstrip().startswith('"') else raw.strip()
        if not line:
            continue
        m = re.match(r"^\[([^\]]+)\]$", line)
        if m:
            cur = m.group(1).lower()
            if cur in out:
                out[cur].append("\0duplicate")
            else:
                out[cur] = []
                order.append(cur)
            continue
        if cur is not None:
            out[cur].append(line)
    return out, order


def strings_of(sec):
    d = {}
    for line in sec.get("strings", []):
        if "=" in line:
            k, v = line.split("=", 1)
            d[k.strip()] = v.strip()
    return d


def model_rows(sec, name):
    rows = []
    for line in sec.get(name.lower(), []):
        if "=" not in line:
            rows.append((None, None, line))
            continue
        left, right = line.split("=", 1)
        parts = [p.strip() for p in right.split(",")]
        rows.append((left.strip(), parts[0], parts[1:]))
    return rows


def addreg_refs(install):
    refs = []
    for line in install:
        directive, _, value = line.partition("=")
        if directive.strip().lower() == "addreg":
            refs.extend(part.strip().lower() for part in value.split(","))
    return refs


def check_ump_defaults(label, sec, installs, want):
    settings = {name.lower() for name in UMP_DEFAULTS}
    rows = {name: [line for line in lines if UMP_REG_ROW.match(line)]
            for name, lines in sec.items()}
    for name, default in UMP_DEFAULTS.items():
        want(rows.get(name.lower()) == [default],
             "%s: [%s] must contain exactly one UMP default in its system's form" % (label, name))
    want(not any(lines for name, lines in rows.items() if name not in settings),
         "%s: UMP default outside the settings sections" % label)
    for name in installs:
        expected = "SettingsNT" if "." in name else "Settings9x"
        refs = addreg_refs(sec.get(name.lower(), []))
        want([ref for ref in refs if ref in settings] == [expected.lower()],
             "%s: [%s] must reference [%s] once as its only settings section" % (label, name, expected))


def check_all(midi_data, aud_data, maker_data, uac1_data):
    """Returns (checks made, failures) for the bytes of the four INFs."""
    checks = [0]
    fails = []

    def want(condition, message):
        checks[0] += 1
        if not condition:
            fails.append(message)

    for label, data in (("rdcumidi.inf", midi_data), ("rdcuaud.inf", aud_data),
                        ("rdcumidm.inf", maker_data), ("uac1wdm.inf", uac1_data)):
        text_checks(data, label, want)
    try:
        mt = midi_data.decode("ascii")
        at = aud_data.decode("ascii")
        kt = maker_data.decode("ascii")
        ut = uac1_data.decode("ascii")
    except UnicodeDecodeError:
        return checks[0], fails or ["not ASCII"]
    # USB Audio 3.0 is on by default (record 0090): each of the two audio INFs writes the
    # RdcUsbAudioUac3 default once in the 9x form and once in the NT form, at 1
    for label, text in (("rdcuaud.inf", at), ("rdcumidm.inf", kt)):
        for form, row_text in (("9x", "HKR,,RdcUsbAudioUac3,0x00000003,01,00,00,00"),
                               ("NT", "HKR,,RdcUsbAudioUac3,0x00010003,1")):
            want(text.count(row_text) == 1 and text.count("HKR,,RdcUsbAudioUac3,") == 2,
                 "%s: the %s default of RdcUsbAudioUac3 is not written once at 1" % (label, form))
    ms, _ = sections(mt)
    as_, _ = sections(at)
    ks, _ = sections(kt)
    us, _ = sections(ut)

    for label, sec, text in (("rdcumidi.inf", ms, mt), ("rdcuaud.inf", as_, at),
                             ("rdcumidm.inf", ks, kt), ("uac1wdm.inf", us, ut)):
        want(not any("\0duplicate" in v for v in sec.values()), "%s: a section twice" % label)
        keys = strings_of(sec)
        body = text.split("[Strings]", 1)[0]
        used = set(KEY_RE.findall("\n".join(l.split(";", 1)[0] for l in body.split("\r\n"))))
        missing = sorted(k for k in used if k not in keys and not k.isdigit())
        want(not missing, "%s: %%key%% with no string: %s" % (label, ", ".join(missing)))

    # the MIDI class INF (question 781; record 0020, section 9.2)
    want(ms.get("manufacturer") == ["%Provider%=Models,NTx86.5.1,NTamd64"],
         "rdcumidi.inf: [Manufacturer] is not %%Provider%%=Models,NTx86.5.1,NTamd64")
    for name in MIDI_MODEL_SECTIONS:
        want(name.lower() in ms, "rdcumidi.inf: no [%s]" % name)
        for _, _, ids in model_rows(ms, name):
            for i in (ids if isinstance(ids, list) else [ids]):
                want(not AUDIO_WIDE.match(i), "rdcumidi.inf: [%s] names the audio-wide id %s" % (name, i))
    rows = model_rows(ms, "Models")
    want([(r[1], r[2]) for r in rows] == [("RDCUMIDI", [MIDI_CLASS_LINE]), ("RDCUMIDI", [MIDI_BY_HAND])],
         "rdcumidi.inf: [Models] is not the class line and the hand-picked id")
    for name in MIDI_MODEL_SECTIONS[1:]:
        rows = model_rows(ms, name)
        want([(r[1], r[2]) for r in rows] == [("RDCUMIDI", [MIDI_BY_HAND])],
             "rdcumidi.inf: [%s] is not the hand-picked id alone" % name)

    # the audio class INF (record 0050, sections 4.3 and 4.4)
    want(as_.get("manufacturer") == [AUD_MANUFACTURER],
         "rdcuaud.inf: [Manufacturer] is not the seven decorations")
    aud_rows = {
        "Models": [("%Generic%", "RDCUAUD", [AUD_IAD]), ("%Generic%", "RDCUAUD", [AUD_AC20]), ("%Generic3%", "RDCUAUD", [AUD_UAC3[0]]), ("%Generic3%", "RDCUAUD", [AUD_UAC3[1]]), ("%Generic3%", "RDCUAUD", [AUD_UAC3[2]]), ("%Generic3%", "RDCUAUD", [AUD_UAC3[3]]), ("%Generic3%", "RDCUAUD", [AUD_UAC3[4]]), ("%Generic3%", "RDCUAUD", [AUD_UAC3[5]]), ("%Generic3%", "RDCUAUD", [AUD_UAC3[6]]), ("%Generic3%", "RDCUAUD", [AUD_UAC3[7]]), ("%Generic3%", "RDCUAUD", [AUD_UAC3[8]]), ("%Generic10%", "RDCUAUD", [AUD_AC10]), ("%Manual%", "RDCUAUD", [AUD_BY_HAND])],
        "Models.NTx86.5.1": [("%Generic%", "RDCUAUDXP", [AUD_IAD]), ("%Generic%", "RDCUAUDXP", [AUD_AC20]), ("%Generic3%", "RDCUAUDXP", [AUD_UAC3[0]]), ("%Generic3%", "RDCUAUDXP", [AUD_UAC3[1]]), ("%Generic3%", "RDCUAUDXP", [AUD_UAC3[2]]), ("%Generic3%", "RDCUAUDXP", [AUD_UAC3[3]]), ("%Generic3%", "RDCUAUDXP", [AUD_UAC3[4]]), ("%Generic3%", "RDCUAUDXP", [AUD_UAC3[5]]), ("%Generic3%", "RDCUAUDXP", [AUD_UAC3[6]]), ("%Generic3%", "RDCUAUDXP", [AUD_UAC3[7]]), ("%Generic3%", "RDCUAUDXP", [AUD_UAC3[8]]), ("%Generic10%", "RDCUAUDXP", [AUD_AC10]), ("%Manual%", "RDCUAUDXP", [AUD_BY_HAND])],
        "Models.NTx86.6.0": [("%Generic%", "RDCUAUDXP", [AUD_IAD]), ("%Generic%", "RDCUAUDXP", [AUD_AC20]), ("%Generic3%", "RDCUAUDXP", [AUD_UAC3[0]]), ("%Generic3%", "RDCUAUDXP", [AUD_UAC3[1]]), ("%Generic3%", "RDCUAUDXP", [AUD_UAC3[2]]), ("%Generic3%", "RDCUAUDXP", [AUD_UAC3[3]]), ("%Generic3%", "RDCUAUDXP", [AUD_UAC3[4]]), ("%Generic3%", "RDCUAUDXP", [AUD_UAC3[5]]), ("%Generic3%", "RDCUAUDXP", [AUD_UAC3[6]]), ("%Generic3%", "RDCUAUDXP", [AUD_UAC3[7]]), ("%Generic3%", "RDCUAUDXP", [AUD_UAC3[8]]), ("%Manual%", "RDCUAUDXP", [AUD_BY_HAND])],
        "Models.NTamd64": [("%Generic%", "RDCUAUD", [AUD_IAD]), ("%Generic%", "RDCUAUD", [AUD_AC20]), ("%Generic3%", "RDCUAUD", [AUD_UAC3[0]]), ("%Generic3%", "RDCUAUD", [AUD_UAC3[1]]), ("%Generic3%", "RDCUAUD", [AUD_UAC3[2]]), ("%Generic3%", "RDCUAUD", [AUD_UAC3[3]]), ("%Generic3%", "RDCUAUD", [AUD_UAC3[4]]), ("%Generic3%", "RDCUAUD", [AUD_UAC3[5]]), ("%Generic3%", "RDCUAUD", [AUD_UAC3[6]]), ("%Generic3%", "RDCUAUD", [AUD_UAC3[7]]), ("%Generic3%", "RDCUAUD", [AUD_UAC3[8]]), ("%Generic10%", "RDCUAUD", [AUD_AC10]), ("%Manual%", "RDCUAUD", [AUD_BY_HAND])],
        "Models.NTamd64.6.0": [("%Generic%", "RDCUAUD", [AUD_IAD]), ("%Generic%", "RDCUAUD", [AUD_AC20]), ("%Generic3%", "RDCUAUD", [AUD_UAC3[0]]), ("%Generic3%", "RDCUAUD", [AUD_UAC3[1]]), ("%Generic3%", "RDCUAUD", [AUD_UAC3[2]]), ("%Generic3%", "RDCUAUD", [AUD_UAC3[3]]), ("%Generic3%", "RDCUAUD", [AUD_UAC3[4]]), ("%Generic3%", "RDCUAUD", [AUD_UAC3[5]]), ("%Generic3%", "RDCUAUD", [AUD_UAC3[6]]), ("%Generic3%", "RDCUAUD", [AUD_UAC3[7]]), ("%Generic3%", "RDCUAUD", [AUD_UAC3[8]]), ("%Manual%", "RDCUAUD", [AUD_BY_HAND])],
        "Models.NTx86.10.0": [("%Manual%", "RDCUAUDXP", [AUD_BY_HAND])],
        "Models.NTamd64.10.0": [("%Manual%", "RDCUAUD", [AUD_BY_HAND])],
    }
    for name, expected in aud_rows.items():
        want(name.lower() in as_, "rdcuaud.inf: no [%s]" % name)
        got = [(r[0], r[1], r[2]) for r in model_rows(as_, name)]
        want(got == expected, "rdcuaud.inf: [%s] is not its exact rows" % name)

    # the manufacturer INF (questions 1151 and 1210)
    want(ks.get("manufacturer") == as_.get("manufacturer"),
         "rdcumidm.inf: [Manufacturer] is not rdcuaud.inf's")
    rows = model_rows(ks, "Models")
    want(len(rows) >= 1, "rdcumidm.inf: [Models] has no row")
    # Finding F1: the real UM-ONE is AC0+MS1 under MI_00, not MI_01.
    # Keep its exact known binding while other verified products may be added.
    want([r for r in rows if r[0] == "%UmOneTab%"] == [
        ("%UmOneTab%", "RDCUAUD", [r"USB\VID_0582&PID_0168&MI_00"])],
         "rdcumidm.inf: UM-ONE must name the grouped MI_00 function exactly")
    seen = set()
    kstr = strings_of(ks)
    for key, install, ids in rows:
        want(install == "RDCUAUD", "rdcumidm.inf: a row not installed by RDCUAUD: %s" % (key,))
        want(isinstance(ids, list) and len(ids) == 1 and FUNCTION_ID.match(ids[0]) is not None,
             "rdcumidm.inf: a row whose id is not one function's USB\\VID_vvvv&PID_pppp&MI_nn: %s" % (ids,))
        if isinstance(ids, list) and ids:
            want(ids[0].upper() not in seen, "rdcumidm.inf: %s listed twice" % ids[0])
            seen.add(ids[0].upper())
        k = (key or "").strip("%")
        want(key is not None and key.startswith("%") and key.endswith("%") and k in kstr and
             kstr[k].endswith(' (RDC)"'), "rdcumidm.inf: a row's name is not a string ending (RDC): %s" % (key,))
    for name in AUD_MODEL_SECTIONS[1:]:
        want(ks.get(name.lower()) == [], "rdcumidm.inf: [%s] is not empty" % name)
    # [Version] the same but for the catalog each names (scripts/check-infcat.py)
    def nocat(sec):
        v = sec.get("version")
        return None if v is None else [l for l in v if not l.lower().startswith("catalogfile")]
    want(ks.get("version") is not None and nocat(ks) == nocat(as_),
         "rdcumidm.inf: [Version] is not rdcuaud.inf's")

    def install_text(t):
        i = t.find("[SourceDisksNames]")
        j = t.find("[Strings]")
        return t[i:j] if 0 <= i < j else None
    # The lone-interface MIDI default from step 4 and the whole-function
    # audio default must both remain off until alternate 1 is read.
    for label, sec, installs in (("rdcumidi.inf", ms, MIDI_INSTALLS),
                                 ("rdcuaud.inf", as_, AUDIO_INSTALLS),
                                 ("rdcumidm.inf", ks, AUDIO_INSTALLS)):
        check_ump_defaults(label, sec, installs, want)
    for label, section, install in (("rdcuaud.inf", "RDCUAUD", as_.get("rdcuaud", [])),
                                    ("rdcumidi.inf", "RDCUMIDI", ms.get("rdcumidi", [])),
                                    ("uac1wdm.inf", "UAC1", us.get("uac1", []))):
        want("AlsoInstall=KS.Registration(ks.inf),WDMAUDIO.Registration(wdmaudio.inf)" in install,
             "%s: [%s] must install the 9x KS and WDMAudio support" % (label, section))
        directives = {line.partition("=")[0].strip().lower() for line in install}
        want(directives.isdisjoint(("include", "needs")),
             "%s: [%s] must leave source resolution to AlsoInstall" % (label, section))
    want(not any("wdm_sysaudio" in line.lower() for lines in us.values() for line in lines),
         "uac1wdm.inf: leave SysAudio registration to WDMAUDIO.INF")
    for name in AUDIO_INSTALLS:
        install = as_.get(name.lower(), [])
        want("audiosupport" in addreg_refs(install),
             "rdcuaud.inf: [%s] does not install AudioSupport" % name)
        if name != "RDCUAUD":
            want("Include=ks.inf,wdmaudio.inf" in install and
                 "Needs=KS.Registration,WDMAUDIO.Registration.NT" in install,
                 "rdcuaud.inf: [%s] must install the NT KS and WDMAudio support" % name)
        want(as_.get(name.lower() + ".interfaces") == [
            "AddInterface=%KSCATEGORY_AUDIO%,Wave,Wave.Interface",
            "AddInterface=%KSCATEGORY_AUDIO%,Topology,Topology.Interface",
            "AddInterface=%KSCATEGORY_TOPOLOGY%,Topology,Topology.Interface"],
             "rdcuaud.inf: [%s.Interfaces] does not match the PortCls subdevices" % name)
    for name in ("Wave.Interface", "Topology.Interface"):
        want(as_.get(name.lower()) == ["AddReg=" + name + ".Reg"] and
             as_.get(name.lower() + ".reg") == ["HKR,,CLSID,,%Proxy%", "HKR,,FriendlyName,,%Device%"],
             "rdcuaud.inf: [%s] does not install the KS proxy and friendly name" % name)
    support = as_.get("audiosupport", [])
    want("HKR,,AssociatedFilters,,wdmaud" in support and
         'HKR,Drivers,SubClasses,,"wave,midi,mixer"' in support and
         all(r"HKR,Drivers\%s\wdmaud.drv,Driver,,wdmaud.drv" % role in support
             for role in ("wave", "midi", "mixer")),
         "rdcuaud.inf: [AudioSupport] is missing WDMAud registration")
    a, b = install_text(at), install_text(kt)
    want(a is not None and a == b,
         "rdcumidm.inf: the text from [SourceDisksNames] up to [Strings] is not rdcuaud.inf's")
    astr = strings_of(as_)
    for key, guid in (
        ("KSCATEGORY_AUDIO", "{6994AD04-93EF-11D0-A3CC-00A0C9223196}"),
        ("KSCATEGORY_TOPOLOGY", "{DDA54A40-1E4C-11D1-A050-405705C10000}"),
        ("Proxy", "{17CCA71B-ECD7-11D0-B908-00A0C9223196}"),
    ):
        want(astr.get(key) == '"' + guid + '"', "rdcuaud.inf: incorrect %s GUID" % key)
    want(all(k in astr for k in AUD_CLASS_ONLY_STRINGS), "rdcuaud.inf: no Generic, Generic10 or Manual string")
    model_keys = set((r[0] or "").strip("%") for r in rows)
    shared = dict((k, v) for k, v in astr.items() if k not in AUD_CLASS_ONLY_STRINGS)
    want(dict((k, v) for k, v in kstr.items() if k not in model_keys) == shared,
         "rdcumidm.inf: [Strings] is not rdcuaud.inf's less Generic, Generic10 and Manual, with its rows' names")

    # no hardware id is named by two of the three INFs (record 0050, section 4.1)
    claims = {}
    for label, sec, names in (("rdcumidi.inf", ms, MIDI_MODEL_SECTIONS),
                              ("rdcuaud.inf", as_, AUD_MODEL_SECTIONS),
                              ("rdcumidm.inf", ks, ("Models",))):
        for name in names:
            for _, _, ids in model_rows(sec, name):
                for i in (ids if isinstance(ids, list) else [ids]):
                    if i is None:
                        continue
                    key = i.upper()
                    if key in claims and claims[key] != label:
                        want(False, "%s and %s both name %s" % (claims[key], label, i))
                    else:
                        claims[key] = label
    return checks[0], fails


ALTERED = (
    ("UAC1 test INF: install without KS registration", "u",
     "AlsoInstall=KS.Registration(ks.inf),WDMAUDIO.Registration(wdmaudio.inf)",
     "AlsoInstall=WDMAUDIO.Registration(wdmaudio.inf)"),
    ("UAC1 test INF: install without WDMAudio registration", "u",
     "AlsoInstall=KS.Registration(ks.inf),WDMAUDIO.Registration(wdmaudio.inf)",
     "AlsoInstall=KS.Registration(ks.inf)"),
    ("UAC1 test INF: direct SysAudio registration", "u",
     "[Driver.Copy]\r\n", "[SysAudio9x]\r\nHKLM,RunOnce,WDM_SYSAUDIO,,streamci.dll\r\n[Driver.Copy]\r\n"),
    ("audio INF: NT UMP on by default", "a",
     UMP_DEFAULTS["SettingsNT"], "HKR,,RdcUsbMidiUmp,0x00010003,1",
     "rdcuaud.inf: [SettingsNT] must contain exactly one UMP default"),
    ("audio INF: NT UMP encoding in the 9x section", "a",
     UMP_DEFAULTS["Settings9x"], UMP_DEFAULTS["SettingsNT"],
     "rdcuaud.inf: [Settings9x] must contain exactly one UMP default"),
    ("maker INF: 9x install referencing both settings sections", "m",
     "AddReg=Loader9x,AudioSupport,Settings9x", "AddReg=Loader9x,AudioSupport,Settings9x,SettingsNT",
     "rdcumidm.inf: [RDCUAUD] must reference [Settings9x] once"),
    ("maker INF: 9x UMP default missing", "m",
     UMP_DEFAULTS["Settings9x"] + "\r\n", "",
     "rdcumidm.inf: [Settings9x] must contain exactly one UMP default"),
    ('audio INF: RDCUAUD missing AudioSupport', "a",
     "AddReg=Loader9x,AudioSupport,Settings9x", "AddReg=Loader9x,Settings9x"),
    ("audio INF: the 9x install without KS registration", "a",
     "AlsoInstall=KS.Registration(ks.inf),WDMAUDIO.Registration(wdmaudio.inf)",
     "AlsoInstall=WDMAUDIO.Registration(wdmaudio.inf)"),
    ("audio INF: the 9x install without WDMAudio registration", "a",
     "AlsoInstall=KS.Registration(ks.inf),WDMAUDIO.Registration(wdmaudio.inf)",
     "AlsoInstall=KS.Registration(ks.inf)"),
    ("audio INF: Include in the 9x install", "a",
     "[RDCUAUD]\r\n", "[RDCUAUD]\r\niNcLuDe = ks.inf\r\n"),
    ("audio INF: Needs in the 9x install", "a",
     "[RDCUAUD]\r\n", "[RDCUAUD]\r\nNeeds=KS.Registration\r\n"),
    ("midi INF: the 9x install without WDMAudio registration", "c",
     "AlsoInstall=KS.Registration(ks.inf),WDMAUDIO.Registration(wdmaudio.inf)",
     "AlsoInstall=KS.Registration(ks.inf)"),
    ("midi INF: Include in the 9x install", "c",
     "[RDCUMIDI]\r\n", "[RDCUMIDI]\r\nInclude=ks.inf\r\n"),
    ('audio INF: RDCUAUD.NT missing AudioSupport', "a",
     '[RDCUAUD.NT]\r\nInclude=ks.inf,wdmaudio.inf\r\nNeeds=KS.Registration,WDMAUDIO.Registration.NT\r\nCopyFiles=Driver.Copy.NT\r\nAddReg=AudioSupport,SettingsNT\r\nReboot\r\n\r\n; XP and later, x86.', '[RDCUAUD.NT]\r\nInclude=ks.inf,wdmaudio.inf\r\nNeeds=KS.Registration,WDMAUDIO.Registration.NT\r\nCopyFiles=Driver.Copy.NT\r\nAddReg=SettingsNT\r\nReboot\r\n\r\n; XP and later, x86.'),
    ('audio INF: RDCUAUDXP.NT missing AudioSupport', "a",
     '[RDCUAUDXP.NT]\r\nInclude=ks.inf,wdmaudio.inf\r\nNeeds=KS.Registration,WDMAUDIO.Registration.NT\r\nCopyFiles=Driver.Copy.NT\r\nAddReg=AudioSupport,SettingsNT', '[RDCUAUDXP.NT]\r\nInclude=ks.inf,wdmaudio.inf\r\nNeeds=KS.Registration,WDMAUDIO.Registration.NT\r\nCopyFiles=Driver.Copy.NT\r\nAddReg=SettingsNT'),
    ('audio INF: RDCUAUD.NTamd64 missing AudioSupport', "a",
     '[RDCUAUD.NTamd64]\r\nInclude=ks.inf,wdmaudio.inf\r\nNeeds=KS.Registration,WDMAUDIO.Registration.NT\r\nCopyFiles=Driver.Copy.NT\r\nAddReg=AudioSupport,SettingsNT', '[RDCUAUD.NTamd64]\r\nInclude=ks.inf,wdmaudio.inf\r\nNeeds=KS.Registration,WDMAUDIO.Registration.NT\r\nCopyFiles=Driver.Copy.NT\r\nAddReg=SettingsNT'),
    ("midi INF: NT UMP default missing", "c",
     UMP_DEFAULTS["SettingsNT"] + "\r\n", ""),
    ("midi INF: 9x UMP default twice", "c",
     UMP_DEFAULTS["Settings9x"], UMP_DEFAULTS["Settings9x"] + "\r\n" + UMP_DEFAULTS["Settings9x"]),
    ("midi INF: an extra UMP default in MidiSupport", "c",
     "[MidiSupport]\r\n", "[MidiSupport]\r\n" + UMP_DEFAULTS["SettingsNT"] + "\r\n"),
    ("midi INF: 9x install referencing NT settings", "c",
     "AddReg=Loader9x,MidiSupport,Settings9x", "AddReg=Loader9x,MidiSupport,SettingsNT"),
    ("midi INF: a class line on the audio control subclass", "c",
     "%Generic%=RDCUMIDI,USB\\Class_01&SubClass_03&Prot_00", "%Generic%=RDCUMIDI,USB\\Class_01&SubClass_01&Prot_00"),
    ("midi INF: the bare audio class", "c",
     "%Manual%=RDCUMIDI,RDCUMIDI_BY_HAND\r\n\r\n[Models.NTx86.5.1]",
     "%Manual%=RDCUMIDI,RDCUMIDI_BY_HAND\r\n%Generic%=RDCUMIDI,USB\\Class_01\r\n\r\n[Models.NTx86.5.1]"),
    ("midi INF: the class line on XP", "c",
     "[Models.NTx86.5.1]\r\n%Manual%=RDCUMIDI,RDCUMIDI_BY_HAND",
     "[Models.NTx86.5.1]\r\n%Generic%=RDCUMIDI,USB\\Class_01&SubClass_03&Prot_00\r\n%Manual%=RDCUMIDI,RDCUMIDI_BY_HAND"),
    ("audio INF: the 1.0 line in a 6.0 decoration", "a",
     "[Models.NTx86.6.0]\r\n%Generic%=RDCUAUDXP,USB\\Class_01&SubClass_00&Prot_20",
     "[Models.NTx86.6.0]\r\n%Generic10%=RDCUAUDXP,USB\\Class_01&SubClass_01&Prot_00\r\n%Generic%=RDCUAUDXP,USB\\Class_01&SubClass_00&Prot_20"),
    ("audio INF: the 1.0 line missing from [Models]", "a",
     "[Models]\r\n%Generic%=RDCUAUD,USB\\Class_01&SubClass_00&Prot_20\r\n%Generic%=RDCUAUD,USB\\Class_01&SubClass_01&Prot_20\r\n%Generic3%=RDCUAUD,USB\\Class_01&SubClass_00&Prot_30\r\n%Generic3%=RDCUAUD,USB\\Class_01&SubClass_01&Prot_30\r\n%Generic3%=RDCUAUD,USB\\Class_01&SubClass_20&Prot_30\r\n%Generic3%=RDCUAUD,USB\\Class_01&SubClass_21&Prot_30\r\n%Generic3%=RDCUAUD,USB\\Class_01&SubClass_22&Prot_30\r\n%Generic3%=RDCUAUD,USB\\Class_01&SubClass_23&Prot_30\r\n%Generic3%=RDCUAUD,USB\\Class_01&SubClass_24&Prot_30\r\n%Generic3%=RDCUAUD,USB\\Class_01&SubClass_25&Prot_30\r\n%Generic3%=RDCUAUD,USB\\Class_01&SubClass_26&Prot_30\r\n%Generic10%=RDCUAUD,USB\\Class_01&SubClass_01&Prot_00",
     "[Models]\r\n%Generic%=RDCUAUD,USB\\Class_01&SubClass_00&Prot_20\r\n%Generic%=RDCUAUD,USB\\Class_01&SubClass_01&Prot_20"),
    ("audio INF: the MIDI class line", "a",
     "[Models]\r\n%Generic%=RDCUAUD,USB\\Class_01&SubClass_00&Prot_20",
     "[Models]\r\n%Generic%=RDCUAUD,USB\\Class_01&SubClass_03&Prot_00\r\n%Generic%=RDCUAUD,USB\\Class_01&SubClass_00&Prot_20"),
    ("audio INF: the NT UAC3 default is 0", "a",
     "HKR,,RdcUsbAudioUac3,0x00010003,1", "HKR,,RdcUsbAudioUac3,0x00010003,0"),
    ("audio INF: the 9x UAC3 default is missing", "a",
     "HKR,,RdcUsbAudioUac3,0x00000003,01,00,00,00\r\n", ""),
    ("maker INF: the NT UAC3 default is twice", "m",
     "HKR,,RdcUsbAudioUac3,0x00010003,1", "HKR,,RdcUsbAudioUac3,0x00010003,1\r\nHKR,,RdcUsbAudioUac3,0x00010003,1"),
    ("audio INF: a 3.0 line on 10.0", "a",
     "[Models.NTx86.10.0]\r\n%Manual%=RDCUAUDXP,RDCUAUD_BY_HAND",
     "[Models.NTx86.10.0]\r\n%Generic3%=RDCUAUDXP,USB\\Class_01&SubClass_01&Prot_30\r\n%Manual%=RDCUAUDXP,RDCUAUD_BY_HAND"),
    ("audio INF: the 3.0 function line missing from Vista to 8.1 x86", "a",
     "[Models.NTx86.6.0]\r\n%Generic%=RDCUAUDXP,USB\\Class_01&SubClass_00&Prot_20\r\n%Generic%=RDCUAUDXP,USB\\Class_01&SubClass_01&Prot_20\r\n%Generic3%=RDCUAUDXP,USB\\Class_01&SubClass_00&Prot_30\r\n",
     "[Models.NTx86.6.0]\r\n%Generic%=RDCUAUDXP,USB\\Class_01&SubClass_00&Prot_20\r\n%Generic%=RDCUAUDXP,USB\\Class_01&SubClass_01&Prot_20\r\n"),
    ("audio INF: the 1.0 line on 10.0", "a",
     "[Models.NTx86.10.0]\r\n%Manual%=RDCUAUDXP,RDCUAUD_BY_HAND",
     "[Models.NTx86.10.0]\r\n%Generic10%=RDCUAUDXP,USB\\Class_01&SubClass_01&Prot_00\r\n%Manual%=RDCUAUDXP,RDCUAUD_BY_HAND"),
    ("audio INF: the 1.0 line in a lower-case 6.0 decoration", "a",
     "[Models.NTamd64.6.0]\r\n%Generic%=RDCUAUD,USB\\Class_01&SubClass_00&Prot_20\r\n%Generic%=RDCUAUD,USB\\Class_01&SubClass_01&Prot_20\r\n%Generic3%=RDCUAUD,USB\\Class_01&SubClass_00&Prot_30\r\n%Generic3%=RDCUAUD,USB\\Class_01&SubClass_01&Prot_30\r\n%Generic3%=RDCUAUD,USB\\Class_01&SubClass_20&Prot_30\r\n%Generic3%=RDCUAUD,USB\\Class_01&SubClass_21&Prot_30\r\n%Generic3%=RDCUAUD,USB\\Class_01&SubClass_22&Prot_30\r\n%Generic3%=RDCUAUD,USB\\Class_01&SubClass_23&Prot_30\r\n%Generic3%=RDCUAUD,USB\\Class_01&SubClass_24&Prot_30\r\n%Generic3%=RDCUAUD,USB\\Class_01&SubClass_25&Prot_30\r\n%Generic3%=RDCUAUD,USB\\Class_01&SubClass_26&Prot_30\r\n%Manual%=RDCUAUD,RDCUAUD_BY_HAND",
     "[Models.NTamd64.6.0]\r\n%Generic%=RDCUAUD,USB\\Class_01&SubClass_00&Prot_20\r\n%Generic%=RDCUAUD,USB\\Class_01&SubClass_01&Prot_20\r\n%Generic3%=RDCUAUD,USB\\Class_01&SubClass_00&Prot_30\r\n%Generic3%=RDCUAUD,USB\\Class_01&SubClass_01&Prot_30\r\n%Generic3%=RDCUAUD,USB\\Class_01&SubClass_20&Prot_30\r\n%Generic3%=RDCUAUD,USB\\Class_01&SubClass_21&Prot_30\r\n%Generic3%=RDCUAUD,USB\\Class_01&SubClass_22&Prot_30\r\n%Generic3%=RDCUAUD,USB\\Class_01&SubClass_23&Prot_30\r\n%Generic3%=RDCUAUD,USB\\Class_01&SubClass_24&Prot_30\r\n%Generic3%=RDCUAUD,USB\\Class_01&SubClass_25&Prot_30\r\n%Generic3%=RDCUAUD,USB\\Class_01&SubClass_26&Prot_30\r\n%Manual%=RDCUAUD,RDCUAUD_BY_HAND\r\n\r\n[models.ntx86.6.0]\r\n%Generic10%=RDCUAUDXP,USB\\Class_01&SubClass_01&Prot_00"),
    ("audio INF: the 1.0 line's string is not Generic10", "a",
     "[Models]\r\n%Generic%=RDCUAUD,USB\\Class_01&SubClass_00&Prot_20\r\n%Generic%=RDCUAUD,USB\\Class_01&SubClass_01&Prot_20\r\n%Generic3%=RDCUAUD,USB\\Class_01&SubClass_00&Prot_30\r\n%Generic3%=RDCUAUD,USB\\Class_01&SubClass_01&Prot_30\r\n%Generic3%=RDCUAUD,USB\\Class_01&SubClass_20&Prot_30\r\n%Generic3%=RDCUAUD,USB\\Class_01&SubClass_21&Prot_30\r\n%Generic3%=RDCUAUD,USB\\Class_01&SubClass_22&Prot_30\r\n%Generic3%=RDCUAUD,USB\\Class_01&SubClass_23&Prot_30\r\n%Generic3%=RDCUAUD,USB\\Class_01&SubClass_24&Prot_30\r\n%Generic3%=RDCUAUD,USB\\Class_01&SubClass_25&Prot_30\r\n%Generic3%=RDCUAUD,USB\\Class_01&SubClass_26&Prot_30\r\n%Generic10%=RDCUAUD,USB\\Class_01&SubClass_01&Prot_00",
     "[Models]\r\n%Generic%=RDCUAUD,USB\\Class_01&SubClass_00&Prot_20\r\n%Generic%=RDCUAUD,USB\\Class_01&SubClass_01&Prot_20\r\n%Generic3%=RDCUAUD,USB\\Class_01&SubClass_00&Prot_30\r\n%Generic3%=RDCUAUD,USB\\Class_01&SubClass_01&Prot_30\r\n%Generic3%=RDCUAUD,USB\\Class_01&SubClass_20&Prot_30\r\n%Generic3%=RDCUAUD,USB\\Class_01&SubClass_21&Prot_30\r\n%Generic3%=RDCUAUD,USB\\Class_01&SubClass_22&Prot_30\r\n%Generic3%=RDCUAUD,USB\\Class_01&SubClass_23&Prot_30\r\n%Generic3%=RDCUAUD,USB\\Class_01&SubClass_24&Prot_30\r\n%Generic3%=RDCUAUD,USB\\Class_01&SubClass_25&Prot_30\r\n%Generic3%=RDCUAUD,USB\\Class_01&SubClass_26&Prot_30\r\n%Generic%=RDCUAUD,USB\\Class_01&SubClass_01&Prot_00"),
    ("maker INF: UM-ONE streaming interface instead of grouped function", "m",
     "USB\\VID_0582&PID_0168&MI_00", "USB\\VID_0582&PID_0168&MI_01"),
    ("maker INF: UM-ONE vendor mode", "m",
     "USB\\VID_0582&PID_0168&MI_00", "USB\\VID_0582&PID_012A&MI_00"),
    ("maker INF: UM-ONE row missing", "m",
     "%UmOneTab%=RDCUAUD,USB\\VID_0582&PID_0168&MI_00", ""),
    ("maker INF: a class line", "m",
     "%UmOneTab%=RDCUAUD,USB\\VID_0582&PID_0168&MI_00",
     "%UmOneTab%=RDCUAUD,USB\\VID_0582&PID_0168&MI_00\r\n%UmOneTab%=RDCUAUD,USB\\Class_01&SubClass_01&Prot_00"),
    ("maker INF: a whole device's id", "m",
     "USB\\VID_0582&PID_0168&MI_00", "USB\\VID_0582&PID_0168"),
    ("maker INF: a row on XP", "m",
     "[Models.NTx86.5.1]\r\n", "[Models.NTx86.5.1]\r\n%UmOneTab%=RDCUAUD,USB\\VID_0582&PID_0168&MI_00\r\n"),
    ("maker INF: another install section", "m",
     "%UmOneTab%=RDCUAUD,", "%UmOneTab%=RDCUAUDX,"),
    ("maker INF: the 9x install without WDMAudio registration", "m",
     "AlsoInstall=KS.Registration(ks.inf),WDMAUDIO.Registration(wdmaudio.inf)",
     "AlsoInstall=KS.Registration(ks.inf)"),
    ("maker INF: the service's start type", "m",
     "StartType=3", "StartType=2"),
    ("maker INF: a shared string changed", "m",
     'Device="USB Audio (RDC)"', 'Device="USB Audio"'),
    ("maker INF: a row's name with no string", "m",
     'UmOneTab="Roland UM-ONE mk2, class compliant mode (RDC)"\r\n', ""),
    ("maker INF: a row's name without (RDC)", "m",
     'UmOneTab="Roland UM-ONE mk2, class compliant mode (RDC)"', 'UmOneTab="Roland UM-ONE mk2"'),
    ("maker INF: another class", "m", "Class=MEDIA", "Class=Ports"),
    ("maker INF: another provider in [Version]", "m", "Provider=%Provider%", "Provider=%Mfg%"),
    ("maker INF: a row twice", "m",
     "%UmOneTab%=RDCUAUD,USB\\VID_0582&PID_0168&MI_00",
     "%UmOneTab%=RDCUAUD,USB\\VID_0582&PID_0168&MI_00\r\n%UmOneTab%=RDCUAUD,USB\\VID_0582&PID_0168&MI_00"),
    ("maker INF: a line ended by LF alone", "m", "[Models.NTamd64.10.0]\r\n", "[Models.NTamd64.10.0]\n"),
    ("maker INF: a byte that is not ASCII", "m", "[Models.NTamd64.10.0]", "[Models.NTamd64.10.0]\xe9"),
)


def main():
    ap = argparse.ArgumentParser(description="the MIDI and audio installation files")
    ap.add_argument("--self-test", action="store_true")
    a = ap.parse_args()
    with open(MIDI_INF, "rb") as f:
        midi_data = f.read()
    with open(AUD_INF, "rb") as f:
        aud_data = f.read()
    with open(MAKER_INF, "rb") as f:
        maker_data = f.read()
    with open(UAC1_INF, "rb") as f:
        uac1_data = f.read()
    inputs = {"c": midi_data, "a": aud_data, "m": maker_data, "u": uac1_data}
    checks, fails = check_all(*inputs.values())
    for x in fails:
        print("FAIL: " + x)
    if fails:
        print("check-midinf: %d checks, %d failures" % (checks, len(fails)))
        return 1
    print("OK: check-midinf: rdcumidi.inf, rdcuaud.inf, rdcumidm.inf and uac1wdm.inf, %d checks, no failures" % checks)
    if not a.self_test:
        return 0
    missed = []
    for name, which, old, new, *expected in ALTERED:
        src = inputs[which].decode("ascii")
        if src.count(old) != 1:
            missed.append("%s: its fragment is not in the file once" % name)
            continue
        alt = src.replace(old, new).encode("latin-1")
        variant = dict(inputs)
        variant[which] = alt
        _, f2 = check_all(*variant.values())
        if not f2:
            missed.append("%s: not caught" % name)
        elif expected and not any(message.startswith(expected[0]) for message in f2):
            missed.append("%s: expected failure not reported" % name)
    for x in missed:
        print("FAIL: altered copy " + x)
    if missed:
        print("FAIL: check-midinf self-test: %d of %d altered copies not caught" % (len(missed), len(ALTERED)))
        return 1
    print("OK: check-midinf self-test: %d of %d altered copies caught" % (len(ALTERED), len(ALTERED)))
    return 0


if __name__ == "__main__":
    sys.exit(main())
