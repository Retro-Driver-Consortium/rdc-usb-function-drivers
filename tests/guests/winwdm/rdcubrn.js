// rdcubrn.js - the IMAPI2 script of the class guest rig's optical case
// (tests/guests/winwdm/README.md, case uasburn, legs imapi2-burn, imapi2-erase
// and native-writer-260 on Windows 7). Test code only, run by cscript.
//   cscript //nologo rdcubrn.js burn X: FOLDER   FOLDER's files burnt to the
//       recorder whose volume is X: (ISO 9660 and Joliet, media closed)
//   cscript //nologo rdcubrn.js erase X: FOLDER  quick erase of that recorder's
//       CD-RW (FOLDER unused)
// Each line starts "IM "; the last is "IM burn|erase PASS ms=N" or
// "IM burn|erase FAIL hr=N text"; the exit code is 0 only with PASS.
// Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.

function findRecorder(letter) {
    var master = new ActiveXObject("IMAPI2.MsftDiscMaster2");
    var found = null;
    for (var i = 0; i < master.Count; ++i) {
        var recorder = new ActiveXObject("IMAPI2.MsftDiscRecorder2");
        recorder.InitializeDiscRecorder(master.Item(i));
        var paths = new VBArray(recorder.VolumePathNames).toArray();
        for (var j = 0; j < paths.length; ++j) {
            if (paths[j].toUpperCase() == letter + "\\") {
                if (found) throw new Error("ambiguous recorder");
                found = recorder;
            }
        }
    }
    if (!found) throw new Error("writer drive letter not found");
    return found;
}

var mode = WScript.Arguments.length ? WScript.Arguments(0) : "unknown";
try {
    if (WScript.Arguments.length != 3 || (mode != "burn" && mode != "erase"))
        throw new Error("expected burn|erase, drive letter and fixture folder");
    var recorder = findRecorder(WScript.Arguments(1).toUpperCase());
    WScript.Echo("IM drive=" + WScript.Arguments(1) + " id=" + recorder.ActiveDiscRecorder);
    var start = new Date().getTime();
    if (mode == "erase") {
        var erase = new ActiveXObject("IMAPI2.MsftDiscFormat2Erase");
        erase.Recorder = recorder;
        erase.ClientName = "RDC UAS writer probe";
        erase.FullErase = false;
        erase.EraseMedia();
    } else {
        var writer = new ActiveXObject("IMAPI2.MsftDiscFormat2Data");
        writer.Recorder = recorder;
        writer.ClientName = "RDC UAS writer probe";
        writer.ForceMediaToBeClosed = true;
        var image = new ActiveXObject("IMAPI2FS.MsftFileSystemImage");
        image.ChooseImageDefaults(recorder);
        image.FileSystemsToCreate = 3; // ISO 9660 and Joliet
        image.VolumeName = "RDCBURN";
        image.Root.AddTree(WScript.Arguments(2), false);
        writer.Write(image.CreateResultImage().ImageStream);
    }
    WScript.Echo("IM " + mode + " PASS ms=" + (new Date().getTime() - start));
    WScript.Quit(0);
} catch (err) {
    WScript.Echo("IM " + mode + " FAIL hr=" + err.number + " " + err.description);
    WScript.Quit(1);
}
