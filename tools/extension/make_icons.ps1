# Writes the browser extension icons extension/icons/fr-{16,32,48,128}.png from art/, the same way as
# tools/make_icons.ps1: a size with its own PNG in art/ (16, 32) is copied, the others are scaled from art/fr-1024.png.
# Run from anywhere: powershell -File tools/extension/make_icons.ps1
$ErrorActionPreference = 'Stop'
Add-Type -AssemblyName System.Drawing
$root = Split-Path (Split-Path $PSScriptRoot -Parent) -Parent
$art = Join-Path $root 'art'
$out = Join-Path $root 'extension\icons'
New-Item -ItemType Directory -Force $out | Out-Null

foreach ($size in 16, 32, 48, 128) {
    $dst = Join-Path $out "fr-$size.png"
    $p = Join-Path $art "fr-$size.png"
    if (Test-Path $p) { Copy-Item $p $dst -Force; continue }
    $src = [System.Drawing.Bitmap]::new((Join-Path $art 'fr-1024.png'))
    $bmp = [System.Drawing.Bitmap]::new($size, $size, [System.Drawing.Imaging.PixelFormat]::Format32bppArgb)
    $g = [System.Drawing.Graphics]::FromImage($bmp)
    $g.InterpolationMode = 'HighQualityBicubic'; $g.PixelOffsetMode = 'HighQuality'; $g.CompositingQuality = 'HighQuality'
    $g.DrawImage($src, 0, 0, $size, $size)
    $g.Dispose(); $src.Dispose()
    $bmp.Save($dst, [System.Drawing.Imaging.ImageFormat]::Png)
    $bmp.Dispose()
}
Get-ChildItem $out | ForEach-Object { "{0} {1} bytes" -f $_.Name, $_.Length }
