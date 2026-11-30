"""Throwaway signing shared by guest rigs; no certificate operations in selftest.

Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
"""
import os
import re
import subprocess
import sys


def sign_package(src, out, pfx, passfile, wdk):
    args = ['powershell', '-NoProfile', '-ExecutionPolicy', 'Bypass', '-File',
            os.path.join(os.path.dirname(__file__), 'sign-rig.ps1'),
            '-Package', os.fspath(src), '-Out', os.fspath(out), '-Pfx', os.fspath(pfx),
            '-PasswordFile', os.fspath(passfile), '-Wdk', os.fspath(wdk)]
    try:
        p = subprocess.run(args, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True)
        return p.returncode, p.stdout
    except OSError as e:
        return 1, str(e)


# Called as a subroutine with the public certificate path in %1; the caller
# supplies XL and :send, and powers off after return before installing.
PHASE0 = r''' >COM1 echo E0 PHASE 0 signing
certutil -addstore -f Root "%~1" >%XL%\CERT.TXT 2>&1
set "XE1=%ERRORLEVEL%"
certutil -addstore -f TrustedPublisher "%~1" >>%XL%\CERT.TXT 2>&1
>COM1 echo E0 EXIT signing-cert %XE1% %ERRORLEVEL%
call :send signing-cert %XL%\CERT.TXT
if not exist %SystemRoot%\system32\bcdedit.exe (
    >COM1 echo E0 NOTE signing no bcdedit
    goto :eof
)
bcdedit /set testsigning on >%XL%\BCD.TXT 2>&1
set "XBRC=%ERRORLEVEL%"
>COM1 echo E0 EXIT signing-bcdedit %XBRC%
if "%XBRC%"=="0" goto rigbcd
ver | find " 6.0." >NUL
if errorlevel 1 goto rigbcd
>COM1 echo E0 NOTE signing Vista fallback loadoptions DDISABLE_INTEGRITY_CHECKS
bcdedit /set loadoptions DDISABLE_INTEGRITY_CHECKS >>%XL%\BCD.TXT 2>&1
:rigbcd
bcdedit /enum {current} >>%XL%\BCD.TXT 2>&1
call :send signing-bcdedit %XL%\BCD.TXT
goto :eof
'''.replace('\n', '\r\n')


def check_phase0(cert_txt, bcd_txt):
    # Evidence of test signing: the boot entry shows testsigning Yes, or, on the Vista fallback, the load option that
    # switches the integrity checks off.
    return [('certificates', (cert_txt or '').count(
        'CertUtil: -addstore command completed successfully.') == 2),
        ('testsigning', bool(re.search(r'^\s*testsigning\s+Yes\s*$', bcd_txt or '', re.I | re.M)
                             or re.search(r'^\s*loadoptions\s+.*\bDDISABLE_INTEGRITY_CHECKS\b', bcd_txt or '', re.I | re.M)))]


def selftest():
    cert = 'CertUtil: -addstore command completed successfully.\n'
    cases = [(cert * 2, 'testsigning Yes\n', [True, True]),
             (cert, 'testsigning No\n', [False, False]),
             ('', '', [False, False]),
             (cert * 2, 'loadoptions DDISABLE_INTEGRITY_CHECKS\n', [True, True]),
             (cert * 2, 'loadoptions DDISABLE_EVENT_LOGGING\n', [True, False]),
             (cert * 2, 'description testsigning Yes\n', [True, False])]
    failed = sum([v for _, v in check_phase0(c, b)] != expected for c, b, expected in cases)
    failed += int('\n' in PHASE0.replace('\r\n', ''))
    print('rigsign selftest: %d checks, %d failed' % (len(cases) + 1, failed))
    return int(bool(failed))


if __name__ == '__main__':
    sys.exit(selftest() if sys.argv[1:] == ['selftest'] else 1)
