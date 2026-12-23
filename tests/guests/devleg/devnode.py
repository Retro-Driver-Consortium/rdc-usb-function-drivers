"""Generic device guest programs.

Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
"""
import re
import rigsign


def device_args(text):
    """A single model followed by plain scalar properties, passed only to QMP."""
    parts = (text or "").split(",")
    if not re.fullmatch(r"[A-Za-z][A-Za-z0-9_.-]*", parts[0]):
        raise ValueError("device-args needs one device model")
    out = {"driver": parts[0]}
    for prop in parts[1:]:
        if not re.fullmatch(r"[A-Za-z][A-Za-z0-9_.-]*=[A-Za-z0-9_.:/+@-]+", prop):
            raise ValueError("device-args properties must be plain key=value pairs")
        key, value = prop.split("=", 1)
        if key.lower() in ("bus", "port", "id", "driver") or key in out:
            raise ValueError("device-args has a reserved or repeated property: " + key)
        out[key] = value
    if out["driver"] == "usb-storage":
        out.setdefault("drive", "devstick")
        if "removable" in out:
            if out["removable"] not in ("on", "off"):
                raise ValueError("usb-storage removable must be on or off")
            # QMP takes a JSON boolean for this QOM property.
            out["removable"] = out["removable"] == "on"
    return dict(out, bus="x1.0", port="1", id="e0dev")


def validate(hwid, service, binding):
    if not hwid or not re.fullmatch(r"[A-Za-z0-9_&\\.-]+", hwid):
        raise ValueError("hwid must be a hardware-id substring")
    if not service or not re.fullmatch(r"[A-Za-z0-9_.-]+", service):
        raise ValueError("service must be a plain service name")
    if not binding or any(ord(c) < 32 or ord(c) > 126 for c in binding):
        raise ValueError("expect-binding must be nonempty ASCII text")


QUERY = r'''On Error Resume Next
Dim svc, e, ids, hw, found, ok, fso, f, line, p, shell, prefix, v, hwids, compat, driver, started, incomplete
hw = WScript.Arguments(0)
found = False
ok = False
If WScript.Arguments(1) = "stage" Then
    Set shell = CreateObject("WScript.Shell")
    prefix = "HKLM\SOFTWARE\Microsoft\Windows\CurrentVersion\DevicePath"
    v = shell.RegRead(prefix)
    If Err.Number <> 0 Or Len(v) = 0 Then WScript.Quit 2
    If InStr(1, ";" & v & ";", ";C:\DEVPKG;", 1) = 0 Then
        shell.RegWrite prefix, v & ";C:\DEVPKG", "REG_EXPAND_SZ"
    End If
    If Err.Number <> 0 Then WScript.Quit 2
    v = shell.RegRead(prefix)
    If Err.Number <> 0 Or InStr(1, ";" & v & ";", ";C:\DEVPKG;", 1) = 0 Then WScript.Quit 2
    WScript.Echo "DevicePath=" & v
    WScript.Quit 0
End If
If WScript.Arguments(1) = "service" Then
    Set svc = GetObject("winmgmts:{impersonationLevel=impersonate}!\\.\root\cimv2")
    Set ids = svc.ExecQuery("select * from Win32_SystemDriver where Name='@SERVICE@'")
    If Err.Number <> 0 Then WScript.Quit 2
    For Each e In ids
        WScript.Echo "SERVICE_NAME: " & e.Name
        If e.Started Then
            WScript.Echo "STATE: 4 RUNNING"
        Else
            WScript.Echo "STATE: 1 STOPPED"
        End If
        WScript.Quit 0
    Next
    If Err.Number <> 0 Then WScript.Quit 2
    WScript.Echo "SERVICE_MISSING"
    WScript.Quit 1
End If
If WScript.Arguments(1) = "nt" Then
    If WScript.Arguments.Count > 2 Then Set started = started_nodes(WScript.Arguments(2))
    Err.Clear
    Set svc = GetObject("winmgmts:{impersonationLevel=impersonate}!\\.\root\cimv2")
    Set ids = svc.ExecQuery("select * from Win32_PnPEntity")
    Set shell = CreateObject("WScript.Shell")
    If Err.Number <> 0 Then WScript.Quit 2
    For Each e In ids
        hwids = wmi_value(e, "HardwareID")
        compat = wmi_value(e, "CompatibleID")
        If matches(hwids) Or matches(compat) Or InStr(1, e.DeviceID & "", hw, 1) > 0 Then
            driver = field(wmi_value(e, "Service"))
            If driver = "" Then driver = enum_service(e.DeviceID)
            WScript.Echo "NODE|" & e.DeviceID & "|" & field(e.Name) & "|" & field(e.ConfigManagerErrorCode) & "|" & driver & "|" & idtext(hwids) & ";" & idtext(compat)
            If e.ConfigManagerErrorCode = 0 And InStr(1, field(e.Name), "@BINDING@", 1) > 0 And LCase(driver) = LCase("@SERVICE@") Then
                found = True
            Else
                incomplete = True
            End If
            If IsObject(started) Then
                If Not started.Exists(UCase(e.DeviceID)) Then incomplete = True
            End If
        End If
    Next
    ok = (Err.Number = 0)
Else
    Set shell = CreateObject("WScript.Shell")
    Set fso = CreateObject("Scripting.FileSystemObject")
    Err.Clear
    Set f = fso.OpenTextFile(WScript.Arguments(2), 1)
    If Err.Number <> 0 Then WScript.Quit 2
    Do Until f.AtEndOfStream
        line = f.ReadLine
        p = Split(line, "|")
        If UBound(p) >= 4 Then
            If IsNumeric(Trim(p(0))) Then
                prefix = "HKLM\Enum\" & Trim(p(3)) & "\"
                ids = ""
                v = ""
                ids = shell.RegRead(prefix & "HardwareID")
                v = shell.RegRead(prefix & "CompatibleIDs")
                If matches(ids) Or matches(v) Or InStr(1, p(3), hw, 1) > 0 Then
                    WScript.Echo "NODE|" & Trim(p(3)) & "|" & field(Trim(p(4))) & "|" & Replace(Trim(p(2)), "problem=", "") & "||" & idtext(ids) & ";" & idtext(v)
                    If Trim(p(2)) = "problem=0" And InStr(1, p(4), "@BINDING@", 1) > 0 Then found = True
                End If
                ok = True
            End If
        End If
    Loop
    f.Close
End If
If Not ok Then WScript.Quit 2
WScript.Echo "QUERY|OK"
If found And Not incomplete Then WScript.Quit 0
WScript.Quit 1
Function started_nodes(path)
    On Error Resume Next
    Dim filesystem, file, fields, status, nodes
    Set nodes = CreateObject("Scripting.Dictionary")
    Set started_nodes = nodes
    Set filesystem = CreateObject("Scripting.FileSystemObject")
    Set file = filesystem.OpenTextFile(path, 1)
    If Err.Number <> 0 Then Exit Function
    Do Until file.AtEndOfStream
        fields = Split(file.ReadLine, "|")
        If UBound(fields) >= 4 Then
            If Left(Trim(fields(1)), 7) = "status=" And Trim(fields(2)) = "problem=0" Then
                Err.Clear
                status = CLng("&H" & Replace(Mid(Trim(fields(1)), 8), "0x", "", 1, 1, 1))
                If Err.Number = 0 And (status And 8) <> 0 Then nodes(UCase(Trim(fields(3)))) = True
            End If
        End If
    Loop
    file.Close
End Function
Function enum_service(instance)
    On Error Resume Next
    enum_service = ""
    Err.Clear
    enum_service = shell.RegRead("HKLM\SYSTEM\CurrentControlSet\Enum\" & instance & "\Service")
    Err.Clear
End Function
Function wmi_value(o, name)
    On Error Resume Next
    wmi_value = ""
    Err.Clear
    wmi_value = o.Properties_.Item(name).Value
    Err.Clear
End Function
Function field(a)
    field = ""
    If Not IsNull(a) Then field = Replace(a & "", "|", " ")
End Function
Function idtext(a)
    If IsArray(a) Then
        idtext = Join(a, ";")
    Else
        idtext = field(a)
    End If
End Function
Function matches(a)
    Dim x
    matches = False
    If IsArray(a) Then
        For Each x In a
            If InStr(1, x & "", hw, 1) > 0 Then matches = True
        Next
    Else
        matches = (InStr(1, field(a), hw, 1) > 0)
    End If
End Function
'''

SEND = r''':send
if not exist "%~2" goto :eof
>COM1 echo E0 LOG-BEGIN %1
type "%~2">COM1
echo.>COM1
>COM1 echo E0 LOG-END %1
goto :eof
'''


# --hid-status (98 SE): the second HID device, which Windows' own HID minidriver takes by its class, and the reader of
# the HID class stand-in's status record (tests/guests/winwdm/rdcuhcrd.c), which must find none.
HID1_ID = "VID_0627&PID_0001"
HID1_HWID = "USB\\" + HID1_ID           # with its bus: the HID node below the device carries the same ids
HID1_SERVICE = "rdcuhdu"
HID2 = {"driver": "usb-wacom-tablet", "id": "e0dev2", "bus": "x1.0", "port": "2"}
HID2_ID = "VID_056A&PID_0000"
HID2_DRIVER = "hidusb.sys"
# HIDCLASS.SYS of Windows 98 SE (4.10.2222), in bytes; a build of the stand-in is over 47,000.
HID_CLASS_SIZE = 23520
HID_PACKAGE = ("RDCUHDT.INF", "RDCUHDU.SYS", "RDCUHCRD.EXE")
HID_READER = "RDCUHCRD.EXE"
# Reads E0CM's tree: each device's USB node, the driver its key names and the HID nodes below it, and the size of the
# class file on the disk. Exit 0 once the first device (argument "first") or both ("both") have started, one instance
# of each, under its own minidriver and with a started HID node below it.
HID_QUERY = r'''On Error Resume Next
Dim shell, fso, f, name, size, p, id, key, drv, k, cur, level, depth, st, started
Dim want(1), need(1), seen(1), bound(1), child(1)
seen(0) = 0
seen(1) = 0
want(0) = "USB\@HWID1@"
need(0) = "@DRIVER@"
want(1) = "USB\@HWID2@"
need(1) = "@DRIVER2@"
cur = -1
Set shell = CreateObject("WScript.Shell")
Set fso = CreateObject("Scripting.FileSystemObject")
Err.Clear
Set f = fso.OpenTextFile(WScript.Arguments(0), 1)
If Err.Number <> 0 Then WScript.Quit 2
Do Until f.AtEndOfStream
    p = Split(f.ReadLine, "|")
    If UBound(p) >= 4 Then
        depth = CInt(Trim(p(0)))
        id = UCase(Trim(p(3)))
        started = False
        If Left(Trim(p(1)), 7) = "status=" And Trim(p(2)) = "problem=0" Then
            Err.Clear
            st = CLng("&H" & Replace(Mid(Trim(p(1)), 8), "0x", "", 1, 1, 1))
            If Err.Number = 0 Then
                If (st And 8) <> 0 Then started = True
            End If
        End If
        If cur >= 0 Then
            If depth <= level Then cur = -1
        End If
        If cur >= 0 Then
            If started And Left(id, 4) = "HID\" Then
                child(cur) = True
                WScript.Echo "CHILD|" & id
            End If
        Else
            For k = 0 To 1
                If Left(id, Len(want(k))) = UCase(want(k)) Then
                    cur = k
                    seen(k) = seen(k) + 1
                    level = depth
                    key = ""
                    drv = ""
                    key = shell.RegRead("HKLM\Enum\" & id & "\Driver")
                    drv = shell.RegRead("HKLM\System\CurrentControlSet\Services\Class\" & key & "\NTMPDriver")
                    WScript.Echo "HID|" & id & "|" & drv
                    If started And LCase(drv) = LCase(need(k)) Then bound(k) = True
                End If
            Next
        End If
    End If
Loop
f.Close
name = fso.GetSpecialFolder(0) & "\SYSTEM32\DRIVERS\HIDCLASS.SYS"
Err.Clear
size = fso.GetFile(name).Size
If Err.Number = 0 Then WScript.Echo "CLASS|" & size
WScript.Echo "QUERY|OK"
If seen(0) = 1 And bound(0) And child(0) Then
    If WScript.Arguments(1) = "first" Then WScript.Quit 0
    If seen(1) = 1 And bound(1) And child(1) Then WScript.Quit 0
End If
WScript.Quit 1
'''


def guest_files(system="xp", hwid="VID_0525&PID_A4A2", service="usb_rndisx", infs=("rig.inf",), binding="(RDC)",
                inbox=False, hid_status=False):
    if system in ("98se", "me"):
        return guest_9x(hwid, service, infs, binding, inbox, hid_status)
    text = r'''@echo off
setlocal EnableExtensions
set "XC=%~1"
set "XL=C:\E0"
if exist %XL%\DEVDONE.ON goto again
@SIGN@
>COM1 echo E0 PHASE 1 devnode
@STAGE@
:staged
>COM1 echo E0 EXIT install %XRC%
call :send stage %XL%\STAGE.TXT
>COM1 echo E0 WANT plug dev
set /a XW=0
:wait
call :snapshot
if "%XQRC%"=="0" goto arrived
if %XW% GEQ 420 goto arrived
ping -n 11 127.0.0.1 >NUL
set /a XW+=10
goto wait
:arrived
call :send tree %XL%\TREE.TXT
call :send nodes %XL%\NODE.TXT
>COM1 echo E0 EXIT tree %XTRC%
if exist %SystemRoot%\system32\sc.exe goto svcsc
cscript //nologo %XC%:\DEVQ.VBS "@HWID@" service >%XL%\SERVICE.TXT 2>&1
goto svcend
:svcsc
sc query @SERVICE@ >%XL%\SERVICE.TXT 2>&1
:svcend
>COM1 echo E0 EXIT service %ERRORLEVEL%
call :send service %XL%\SERVICE.TXT
>COM1 echo E0 WANT unplug dev
set /a XW=0
:waitgone
ping -n 11 127.0.0.1 >NUL
call :snapshot
find "NODE|" %XL%\NODE.TXT >NUL
if errorlevel 1 goto removed
if %XW% GEQ 110 goto removed
set /a XW+=10
goto waitgone
:removed
call :send tree-after %XL%\TREE.TXT
>COM1 echo E0 EXIT tree-after %XTRC%
echo x>%XL%\DEVDONE.ON
>COM1 echo E0 END
goto off
:again
>COM1 echo E0 END already
:off
>COM1 echo E0 POWEROFF
if exist %SystemRoot%\system32\shutdown.exe (shutdown -s -f -t 0) else (cscript //nologo C:\E0\E0OFF.VBS)
goto :eof
:snapshot
%XC%:\E0CM.EXE tree >%XL%\TREE.TXT 2>&1
set "XTRC=%ERRORLEVEL%"
cscript //nologo %XC%:\DEVQ.VBS "@HWID@" nt %XL%\TREE.TXT >%XL%\NODE.TXT 2>&1
set "XQRC=%ERRORLEVEL%"
goto :eof
'''
    sign = ""
    if system in ("xp64", "vista64", "764", "8164", "1064pc"):
        sign = r'''if exist %XL%\DEV0.ON goto install
echo x>%XL%\DEV0.ON
call :phase0 "%XC%:\PKG\rigtest.cer"
goto off
:install
if not exist %SystemRoot%\system32\bcdedit.exe goto nobcd
bcdedit /enum {current} >%XL%\CURRENT.TXT 2>&1
call :send signing-current %XL%\CURRENT.TXT
:nobcd'''
    if system in ("2000", "xp", "xp64"):
        # SetupAPI needs the INF beside its payload when it copies the files.
        stage = [r'cscript //nologo %XC%:\DEVQ.VBS "@HWID@" stage >>%XL%\STAGE.TXT 2>&1',
                 'set "XRC=%ERRORLEVEL%"']
    else:
        operation = "/add-driver" if system == "1064pc" else "-a"
        stage = []
        for inf in infs:
            stage += [f'pnputil {operation} "C:\\DEVPKG\\{inf}" >>%XL%\\STAGE.TXT 2>&1',
                      'if errorlevel 1 set "XRC=1"']
    copy = [r'xcopy /e /i /y "%XC%:\PKG" C:\DEVPKG >%XL%\STAGE.TXT 2>&1',
            'set "XRC=%ERRORLEVEL%"', 'if not "%XRC%"=="0" goto staged']
    if inbox:
        stage = [r'echo Using the inbox driver>%XL%\STAGE.TXT', 'set "XRC=0"']
    else:
        stage = copy + stage
    text = (text.replace("@SIGN@", sign).replace("@STAGE@", "\n".join(stage))
            .replace("@SERVICE@", service).replace("@HWID@", hwid) + SEND)
    if sign:
        text += ":phase0\n" + rigsign.PHASE0
    return {"E0LEG.CMD": text, "DEVQ.VBS": query_text(service, binding)}


def query_text(service, binding):
    return QUERY.replace('@SERVICE@', service).replace('@BINDING@', binding.replace('"', '""'))


def guest_9x(hwid, service, infs, binding, inbox=False, hid_status=False):
    text = r'''@echo off
set XC=%1
set XL=C:\E0
if exist %XL%\DEVDONE.ON goto again
if exist %XL%\DEVSTG.ON goto plug
echo E0 PHASE 1 stage>COM1
@STAGE@
echo E0 EXIT install 0 >COM1
echo x>%XL%\DEVSTG.ON
goto staged
:stagebad
echo E0 EXIT install 1 >COM1
:staged
call %XC%:\E0SEND.BAT stage %XL%\STAGE.TXT
goto off
:plug
echo E0 PHASE 2 plug>COM1
echo E0 WANT plug dev>COM1
@WAIT@
@HID2@call %XC%:\E0SEND.BAT tree %XL%\TREE.TXT
call %XC%:\E0SEND.BAT nodes %XL%\NODE.TXT
echo E0 EXIT tree %XTRC% >COM1
echo E0 WANT unplug dev>COM1
@REMOVE@
call %XC%:\E0SEND.BAT tree-after %XL%\TREE.TXT
echo E0 EXIT tree-after %XTRC% >COM1
echo x>%XL%\DEVDONE.ON
echo E0 END>COM1
goto off
:again
echo E0 END already>COM1
:off
echo E0 POWEROFF>COM1
rundll32.exe shell32.dll,SHExitWindowsEx 5
'''
    def snapshot(tag, query='DEVQ.VBS "@HWID@" 9x %XL%\\TREE.TXT >%XL%\\NODE.TXT'):
        return (r'''%XC%:\E0CM.EXE tree >%XL%\TREE.TXT
if errorlevel 1 goto bad@TAG@
set XTRC=0
goto good@TAG@
:bad@TAG@
set XTRC=1
:good@TAG@
cscript //nologo %XC%:\@QUERY@
''').replace('@TAG@', tag).replace('@QUERY@', query)
    # Unrolled bounded waits also work under COMMAND.COM.
    wait = snapshot('tree')
    for i in range(42):
        wait += 'if not errorlevel 1 goto have\ncall %XC%:\\E0NAP.BAT x\n' + snapshot('w%d' % i)
    wait += ':have\n'
    second = ''
    if hid_status:
        # The second device once the first is served, so that its wizard does not hold back the first's HID node;
        # the reader only with both served, so that the tree sent is the one it ran on. Few queries, 30 s apart:
        # each starts programs whose task bar buttons change the screen, and the rig answers a wizard only on a
        # screen that has stood still.
        ask = 'HIDQ.VBS %XL%\\TREE.TXT @WHICH@ >%XL%\\HIDQ.TXT'
        wait = ''
        for i in range(20):
            second += snapshot('f%d' % i, ask.replace('@WHICH@', 'first'))
            second += 'if not errorlevel 1 goto first1\ncall %XC%:\\E0NAP.BAT xxx\n'
        second += ('echo E0 NOTE hid-status first device not served>COM1\n'
                   'goto read2\n'
                   ':first1\n'
                   'echo E0 WANT plug dev2>COM1\n')
        for i in range(40):
            second += 'call %XC%:\\E0NAP.BAT xxx\n' + snapshot('v%d' % i, ask.replace('@WHICH@', 'both'))
            second += 'if not errorlevel 1 goto have2\n'
        second += ('echo E0 NOTE hid-status not ready>COM1\n'
                   'goto read2\n'
                   ':have2\n'
                   'C:\\DEVPKG\\' + HID_READER + ' 5 >%XL%\\HS.TXT\n'
                   'call %XC%:\\E0SEND.BAT hs %XL%\\HS.TXT\n'
                   ':read2\n'
                   # the first device's inventory from the last tree taken, the accepted one where both are served
                   'cscript //nologo %XC%:\\DEVQ.VBS "@HWID@" 9x %XL%\\TREE.TXT >%XL%\\NODE.TXT\n'
                   'call %XC%:\\E0SEND.BAT hidq %XL%\\HIDQ.TXT\n')
    remove = ''
    for i in range(12):
        remove += 'call %XC%:\\E0NAP.BAT x\n' + snapshot('r%d' % i)
        remove += 'find "NODE|" %XL%\\NODE.TXT >NUL\nif errorlevel 1 goto gone\n'
    remove += ':gone\n'
    stage = [r'if not exist C:\DEVPKG\NUL md C:\DEVPKG',
             r'xcopy %XC%:\PKG\*.* C:\DEVPKG\ /s /e /y >%XL%\STAGE.TXT',
             'if errorlevel 1 goto stagebad']
    for name in infs:
        stage += [fr'copy /y C:\DEVPKG\{name} %windir%\INF\{name} >>%XL%\STAGE.TXT',
                  'if errorlevel 1 goto stagebad']
    if inbox:
        stage = [r'echo Using the inbox driver>%XL%\STAGE.TXT']
    files = {"E0LEG.BAT": text.replace('@STAGE@', '\n'.join(stage)).replace('@WAIT@', wait).replace('@HID2@', second).replace('@REMOVE@', remove).replace('@HWID@', hwid).replace('@SERVICE@', service), "DEVQ.VBS": query_text(service, binding)}
    if hid_status:
        files["HIDQ.VBS"] = (HID_QUERY.replace('@HWID1@', HID1_ID).replace('@DRIVER@', HID1_SERVICE + '.sys')
                             .replace('@HWID2@', HID2_ID).replace('@DRIVER2@', HID2_DRIVER))
    return files
