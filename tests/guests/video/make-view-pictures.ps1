# Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
param([Parameter(Mandatory)][string]$Package)
$ErrorActionPreference = 'Stop'
Add-Type -AssemblyName System.Drawing
$directory = (Get-Item -LiteralPath $Package).FullName

function Write-Reference($name, $width, $height, $format) {
    $picture = [System.Drawing.Bitmap]::new($width, $height,
        [System.Drawing.Imaging.PixelFormat]::Format24bppRgb)
    try {
        $bars = @([System.Drawing.Color]::White, [System.Drawing.Color]::Red,
                  [System.Drawing.Color]::Green, [System.Drawing.Color]::Blue)
        for ($y = 0; $y -lt $height; $y++) {
            for ($x = 0; $x -lt $width; $x++) {
                $index = [Math]::Floor(4 * $x / $width)
                if ($y -ge ($height / 2)) { $index = 3 - $index }
                $picture.SetPixel($x, $y, $bars[$index])
            }
        }
        $picture.Save((Join-Path $directory $name), $format)
    } finally {
        $picture.Dispose()
    }
}

Write-Reference 'REF.BMP' 24 16 ([System.Drawing.Imaging.ImageFormat]::Bmp)
Write-Reference 'REF.JPG' 32 24 ([System.Drawing.Imaging.ImageFormat]::Jpeg)
