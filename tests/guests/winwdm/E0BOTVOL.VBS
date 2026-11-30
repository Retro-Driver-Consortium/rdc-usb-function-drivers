' Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
Option Explicit

Dim letter, wmi, volume, partition, disk, diskId, disks
Dim tree, fields, depth, usbDepth, storejets, found
Const storejet = "USB\VID_174C&PID_5106\"

If WScript.Arguments.Count <> 2 Then WScript.Quit 1
letter = UCase(WScript.Arguments(0))
Set wmi = GetObject("winmgmts:\\.\root\cimv2")
Set volume = wmi.Get("Win32_LogicalDisk.DeviceID='" & letter & ":'")
disks = 0
For Each partition In volume.Associators_("Win32_LogicalDiskToPartition", "Win32_DiskPartition")
    For Each disk In partition.Associators_("Win32_DiskDriveToDiskPartition", "Win32_DiskDrive")
        disks = disks + 1
        diskId = UCase(disk.PNPDeviceID)
    Next
Next
If disks <> 1 Then WScript.Quit 1
If Left(diskId, 8) <> "USBSTOR\" Then WScript.Quit 1

Set tree = CreateObject("Scripting.FileSystemObject").OpenTextFile(WScript.Arguments(1), 1)
usbDepth = -1
storejets = 0
found = False
Do Until tree.AtEndOfStream
    fields = Split(tree.ReadLine, " | ", 5)
    If UBound(fields) = 4 Then
        depth = CInt(fields(0))
        If depth <= usbDepth Then usbDepth = -1
        If Left(UCase(Trim(fields(3))), Len(storejet)) = storejet Then
            storejets = storejets + 1
            usbDepth = depth
        ElseIf usbDepth >= 0 And UCase(Trim(fields(3))) = diskId Then
            found = True
        End If
    End If
Loop
tree.Close
If Not found Or storejets <> 1 Then WScript.Quit 1
WScript.Echo letter & ": " & diskId
