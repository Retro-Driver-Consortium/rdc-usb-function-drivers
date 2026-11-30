' MPHOLD.VBS file - a file on the stick opened for writing and kept open
' while the host pulls the stick (record 0027, U3: a removal with a file
' open). C:\E0\HOLD.ON is written once the file is open and its first
' 4 KiB written; then 4 KiB more every 200 ms, at most 600 times, until a
' write fails or the batch file writes C:\E0\HOLD.REL (after the pull),
' which is looked for before each write as well. The handle is kept, write
' error or not, until HOLD.REL is there or 300 s more have passed; then the
' file is closed and C:\E0\HOLD.END says how many writes passed, the error
' that ended them (0 when none did) and "released" or "timeout".
' The waits are Nap's: WScript.Sleep where the script host has it, else
' (98 SE's, whose WScript.Sleep answers error 438) a loop on Timer.
Option Explicit
Dim fso, f, s, n, r, k, how
Set fso = CreateObject("Scripting.FileSystemObject")
On Error Resume Next
Set f = fso.CreateTextFile(WScript.Arguments(0), True)
If Err.Number <> 0 Then
    Mark "C:\E0\HOLD.END", "open-failed " & Err.Number & " " & Err.Description
    WScript.Quit 1
End If
s = String(4096, "x")
f.Write s
Mark "C:\E0\HOLD.ON", "open"
n = 0
how = "timeout"
Do While n < 600
    If fso.FileExists("C:\E0\HOLD.REL") Then
        how = "released"
        Exit Do
    End If
    f.Write s
    If Err.Number <> 0 Then Exit Do
    n = n + 1
    Nap 200
Loop
r = "writes " & n & " error " & Err.Number & " " & Err.Description
Err.Clear
If how <> "released" Then
    For k = 1 To 300
        If fso.FileExists("C:\E0\HOLD.REL") Then
            how = "released"
            Exit For
        End If
        Nap 1000
    Next
End If
f.Close
Mark "C:\E0\HOLD.END", r & " close-error " & Err.Number & " " & how

Sub Mark(p, t)
    Dim m
    Set m = fso.CreateTextFile(p, True)
    m.WriteLine t
    m.Close
End Sub

' ms milliseconds waited; Err left clear, so that a wait is never taken
' for a write's error
Sub Nap(ms)
    Dim t0, e
    On Error Resume Next
    Err.Clear
    WScript.Sleep ms
    If Err.Number = 0 Then Exit Sub
    Err.Clear
    t0 = Timer
    Do
        e = Timer - t0
        If e < 0 Then e = e + 86400
    Loop While e < ms / 1000
End Sub
