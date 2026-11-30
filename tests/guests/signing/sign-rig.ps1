# Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
[CmdletBinding(DefaultParameterSetName='Package')]
param(
    [Parameter(Mandatory=$true, ParameterSetName='Create')][switch]$Create,
    [Parameter(Mandatory=$true, ParameterSetName='Package')][string]$Package,
    [Parameter(Mandatory=$true, ParameterSetName='Package')][string]$Out,
    [Parameter(Mandatory=$true)][string]$Pfx,
    [Parameter(Mandatory=$true)][string]$PasswordFile,
    [Parameter(Mandatory=$true, ParameterSetName='Create')][string]$Cer,
    [string]$Wdk = $env:RDCU_WDK71
)
$ErrorActionPreference = 'Stop'
Set-StrictMode -Version 2
$store = 'Cert:\CurrentUser\My'
$commonName = 'rdc-usb rig test signing (throwaway, not trusted)'
$subject = 'CN="' + $commonName + '"'
$thumb = $null
$pw = $null
$result = 1
$owned = $false
$caBefore = @(Get-ChildItem 'Cert:\CurrentUser\CA' | ForEach-Object { $_.Thumbprint })
# Handle resolution follows junctions and aliases; identities catch UNC aliases
# of the repository, and link counts reject other names for a secret file.
Add-Type @"
using System;
using System.Text;
using System.Runtime.InteropServices;
using Microsoft.Win32.SafeHandles;
public static class RigPath {
    [DllImport("kernel32.dll", CharSet=CharSet.Unicode, SetLastError=true)]
    static extern SafeFileHandle CreateFileW(string p, uint a, uint s, IntPtr x, uint d, uint f, IntPtr t);
    [DllImport("kernel32.dll", CharSet=CharSet.Unicode)]
    static extern uint GetFinalPathNameByHandleW(SafeFileHandle h, StringBuilder b, uint n, uint f);
    [StructLayout(LayoutKind.Sequential)]
    struct Info {
        public uint attr, c1, c2, a1, a2, w1, w2, volume, high, low, links, ih, il;
    }
    [DllImport("kernel32.dll")]
    static extern bool GetFileInformationByHandle(SafeFileHandle h, out Info i);
    public static string[] Read(string p) {
        using (var h = CreateFileW(p, 0, 7, IntPtr.Zero, 3, 0x02000000, IntPtr.Zero)) {
            var b = new StringBuilder(32768);
            Info i;
            if (h.IsInvalid || !GetFileInformationByHandle(h, out i)) throw new Exception("Cannot resolve path: " + p);
            uint n = GetFinalPathNameByHandleW(h, b, (uint)b.Capacity, 0);
            if (n == 0 || n >= b.Capacity) throw new Exception("Cannot resolve path: " + p);
            string s = b.ToString();
            if (s.StartsWith(@"\\?\UNC\")) s = @"\\" + s.Substring(8);
            else if (s.StartsWith(@"\\?\")) s = s.Substring(4);
            return new [] {s, i.volume.ToString("X8")+i.ih.ToString("X8")+i.il.ToString("X8"), i.links.ToString()};
        }
    }
}
"@
function Outside([string]$Path, [bool]$New) {
    $full = [IO.Path]::GetFullPath($Path)
    if ($full.IndexOf(':', 2) -ge 0) { throw 'Alternate streams are refused' }
    if ($New) {
        if (Test-Path -LiteralPath $full) { throw "Already exists: $full" }
        $r = [RigPath]::Read((Split-Path -Parent $full))
    } else {
        if (-not (Test-Path -LiteralPath $full -PathType Leaf)) { throw "Not a file: $full" }
        $r = [RigPath]::Read($full)
        if ($r[2] -ne '1') { throw "Multiple hard links: $full" }
    }
    $d = $r[0]
    while ($d) {
        $v = [RigPath]::Read($d)
        if ($v[1] -eq $script:root[1]) { throw 'Protected paths must be outside the repository' }
        $up = Split-Path -Parent $d
        if ($up -eq $d) { break }
        $d = $up
    }
    if ($New) { return (Join-Path $r[0] (Split-Path -Leaf $full)) }
    return $r[0]
}
function Clean-Line([string]$Line) {
    $quoted = $false
    for ($i=0; $i -lt $Line.Length; $i++) {
        if ($Line[$i] -eq '"') { $quoted = -not $quoted }
        if ($Line[$i] -eq ';' -and -not $quoted) { return $Line.Substring(0,$i).Trim() }
    }
    return $Line.Trim()
}
function Sign([string]$File) {
    $msg = & $script:signtool sign /q /s My /sha1 $script:thumb /fd sha1 $File 2>&1 | Out-String
    if ($LASTEXITCODE -ne 0) { throw "Signing failed: $File : $msg" }
    Write-Output "signed $File"
    $script:count++
}
try {
    $root = [RigPath]::Read((Resolve-Path (Join-Path $PSScriptRoot '../../..')).Path)
    $Pfx = Outside $Pfx ([bool]$Create)
    $PasswordFile = Outside $PasswordFile $false
    if ($Create) { $Cer = Outside $Cer $true }
    else { $Out = Outside $Out $true }
    if ($Create -and $Pfx -ieq $Cer) { throw 'Pfx and Cer must differ' }
    if (-not $Wdk) { throw 'Give -Wdk or set RDCU_WDK71' }
    $signtool = Join-Path $Wdk 'bin/x86/SignTool.exe'
    $makecat = Join-Path $Wdk 'bin/x86/MakeCat.exe'
    foreach ($t in @($signtool,$makecat)) {
        if (-not (Test-Path -LiteralPath $t -PathType Leaf)) { throw "Missing WDK utility: $t" }
    }
    $pw = New-Object Security.SecureString
    $stream = [IO.File]::Open($PasswordFile, 'Open', 'Read', 'Read')
    try {
        while (($b = $stream.ReadByte()) -ge 0 -and $b -ne 10 -and $b -ne 13) {
            if ($b -lt 32 -or $b -gt 126) { throw 'Password must be printable ASCII' }
            $pw.AppendChar([char]$b)
        }
    } finally { $stream.Dispose() }
    if ($pw.Length -eq 0) { throw 'Empty password refused' }
    $pw.MakeReadOnly()
    if ($Create) {
        $cert = New-SelfSignedCertificate -Type CodeSigningCert -Subject $subject -KeyAlgorithm RSA -KeyLength 2048 -HashAlgorithm SHA1 -KeySpec Signature -Provider 'Microsoft Enhanced Cryptographic Provider v1.0' -KeyExportPolicy Exportable -NotBefore (Get-Date).AddYears(-3) -NotAfter (Get-Date).AddYears(2) -CertStoreLocation $store
        $thumb = $cert.Thumbprint
        $owned = $true
        Export-PfxCertificate -Cert $cert -FilePath $Pfx -Password $pw -NoClobber | Out-Null
        try { Export-Certificate -Cert $cert -FilePath $Cer -Type CERT -NoClobber | Out-Null }
        catch { Remove-Item -LiteralPath $Pfx; throw }
        Write-Output 'throwaway rig certificate created'
    } else {
        $data = Get-PfxData -FilePath $Pfx -Password $pw
        $ends = @($data.EndEntityCertificates)
        if ($ends.Count -ne 1 -or @($data.OtherCertificates).Count -ne 0) { throw 'Pfx must contain exactly one certificate' }
        $thumb = $ends[0].Thumbprint
        if ($ends[0].GetNameInfo([Security.Cryptography.X509Certificates.X509NameType]::SimpleName, $false) -ne $commonName) { throw 'Not a throwaway rig certificate' }
        if (Test-Path -LiteralPath "$store\$thumb") { throw 'Certificate already in store; refusing to touch it' }
        $owned = $true
        $cert = Import-PfxCertificate -FilePath $Pfx -Password $pw -CertStoreLocation $store
        if (-not $cert.HasPrivateKey) { throw 'Certificate has no private key' }
        if (-not (Test-Path -LiteralPath $Package -PathType Container)) { throw 'Package is not a folder' }
        $source = [RigPath]::Read((Resolve-Path -LiteralPath $Package).Path)
        if (($Out.TrimEnd('\')+'\').StartsWith($source[0].TrimEnd('\')+'\', [StringComparison]::OrdinalIgnoreCase)) { throw 'Output must not be below source' }
        $secretIds = @(([RigPath]::Read($Pfx))[1], ([RigPath]::Read($PasswordFile))[1])
        # Reject links before copying so a package cannot redirect writes elsewhere.
        $items = @(Get-Item -LiteralPath $Package) + @(Get-ChildItem -LiteralPath $Package -Recurse -Force)
        foreach ($i in $items) {
            if ($i.Attributes -band [IO.FileAttributes]::ReparsePoint) { throw 'Package links are refused' }
            if (-not $i.PSIsContainer -and $secretIds -contains ([RigPath]::Read($i.FullName))[1]) { throw 'Secret file is not a package member' }
            if ($i.Extension -in @('.pfx','.p12','.key')) { throw 'Key material is not a package member' }
        }
        New-Item -ItemType Directory -Path $Out | Out-Null
        foreach ($entry in (Get-ChildItem -LiteralPath $Package -Force)) {
            Copy-Item -LiteralPath $entry.FullName -Destination $Out -Recurse -Force
        }
        $count = 0
        $images = @(Get-ChildItem -LiteralPath $Out -Recurse -Filter '*.sys' -File)
        $infs = @(Get-ChildItem -LiteralPath $Out -Recurse -Filter '*.inf' -File)
        if (-not $images.Count -or -not $infs.Count) { throw 'Package needs images and INFs' }
        foreach ($i in $images) { Sign $i.FullName }
        $catalogs = @{}
        foreach ($inf in $infs) {
            $lines = [IO.File]::ReadAllLines($inf.FullName)
            $section = ''
            $version = -1
            $cats = @{}
            $members = @($inf.Name)
            for ($j=0; $j -lt $lines.Length; $j++) {
                $l = Clean-Line $lines[$j]
                if ($l -match '^\[([^]]+)\]$') {
                    $section = $Matches[1]
                    if ($section -ieq 'Version') { $version = $j }
                    continue
                }
                if ($section -ieq 'Version' -and $l -match '^\s*(CatalogFile(?:\.NT(?:amd64)?)?)\s*=\s*(.+)$') {
                    $cats[$Matches[1]] = $Matches[2].Trim().Trim('"')
                }
                if ($section -like 'SourceDisksNames*' -and $l -match '^[^=]+=\s*([^,]*,){3}\s*[^,\s]') { throw 'SourceDisksNames paths are not supported' }
                if ($section -like 'SourceDisksFiles*' -and $l -match '^([^=]+)=\s*(.*)$') {
                    $name = $Matches[1].Trim().Trim('"')
                    if ($name -match '[\\/:]') { throw 'Source file must be in the INF folder' }
                    if (($Matches[2] -split ',').Count -ge 2 -and (($Matches[2] -split ',')[1]).Trim() -ne '') { throw 'SourceDisksFiles subdirectories are not supported' }
                    if (-not (Test-Path -LiteralPath (Join-Path $inf.DirectoryName $name) -PathType Leaf)) { throw "INF names a file that is not beside it: $name" }
                    $members += $name
                }
            }
            if ($version -lt 0) { throw 'INF has no Version section' }
            $cat = $null
            foreach ($key in @('CatalogFile.NTamd64','CatalogFile.NT','CatalogFile')) {
                if ($cats.ContainsKey($key)) { $cat = $cats[$key]; break }
            }
            if (-not $cat) {
                $cat = $inf.BaseName + '.cat'
                $list = New-Object 'Collections.Generic.List[string]'
                $list.AddRange([string[]]$lines)
                # Only rig copies gain a catalog entry; source INFs stay intact.
                $list.Insert($version+1, "CatalogFile=$cat")
                [IO.File]::WriteAllLines($inf.FullName,$list,[Text.Encoding]::ASCII)
            }
            if ($cat -notmatch '^[A-Za-z0-9_.-]+\.cat$') { throw 'Catalog must be a plain file name' }
            $catpath = Join-Path $inf.DirectoryName $cat
            if ($catalogs.ContainsKey($catpath)) { throw 'INFs must name separate catalogs' }
            $catalogs[$catpath] = $true
            $cdf = @('[CatalogHeader]',"Name=$cat",'PublicVersion=0x0000001','EncodingType=0x00010001','HashAlgorithm=SHA1','CATATTR1=0x10010001:OSAttr:2:5.2,2:6.0,2:6.1,2:6.2,2:6.3,2:10.0','[CatalogFiles]')
            foreach ($m in ($members | Select-Object -Unique)) { $cdf += @("<HASH>$m=$m", "<HASH>${m}ATTR1=0x10010001:File:$m") }
            $cdfpath = Join-Path $inf.DirectoryName ([IO.Path]::GetRandomFileName()+'.cdf')
            [IO.File]::WriteAllLines($cdfpath,$cdf,[Text.Encoding]::ASCII)
            Push-Location -LiteralPath $inf.DirectoryName
            try {
                if (Test-Path -LiteralPath $catpath) { Remove-Item -LiteralPath $catpath }
                $msg = & $makecat -v $cdfpath 2>&1 | Out-String
                if ($LASTEXITCODE -ne 0 -or -not (Test-Path -LiteralPath $catpath)) { throw "Catalog creation failed: $msg" }
            } finally { Pop-Location; Remove-Item -LiteralPath $cdfpath }
            Sign $catpath
        }
        Export-Certificate -Cert $cert -FilePath (Join-Path $Out 'rigtest.cer') -Type CERT | Out-Null
        Write-Output "signed $count files"
    }
    $result = 0
} catch { Write-Output $_.Exception.Message }
finally {
    if ($pw) { $pw.Dispose() }
    if ($owned -and $thumb) {
        foreach ($s in @('Cert:\CurrentUser\CA',$store)) {
            if (($s -eq $store -or $caBefore -notcontains $thumb) -and (Test-Path -LiteralPath "$s\$thumb")) {
                try {
                    if ($s -eq $store) { Remove-Item -LiteralPath "$s\$thumb" -DeleteKey }
                    else { Remove-Item -LiteralPath "$s\$thumb" }
                } catch { Write-Output 'Certificate cleanup failed'; $result = 1 }
            }
        }
    }
}
exit $result
