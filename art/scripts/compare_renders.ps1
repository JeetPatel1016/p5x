# P5X — Copyright (c) 2026 Jeet Patel. Licensed under GPL-3.0-or-later.
#
# Determinism check for the art pipeline (13-art-pipeline.md § Tests): render twice into two folders,
# then compare every PNG pixel by pixel. Passes when no channel differs by more than 1/255 (the
# denoiser varies a few pixels by that much between runs; DECISIONS.md 2026-11-30).
#   blender -b -P art/scripts/render_all.py -- --scale 1 --out build/art-det/a
#   blender -b -P art/scripts/render_all.py -- --scale 1 --out build/art-det/b
#   powershell -ExecutionPolicy Bypass -File art/scripts/compare_renders.ps1 build/art-det/a build/art-det/b

param([Parameter(Mandatory)][string]$A, [Parameter(Mandatory)][string]$B, [int]$Tolerance = 1)
Add-Type -AssemblyName System.Drawing

function Read-Pixels($path) {
  $bmp = [System.Drawing.Bitmap]::FromFile((Resolve-Path $path))
  $rect = New-Object System.Drawing.Rectangle 0, 0, $bmp.Width, $bmp.Height
  $data = $bmp.LockBits($rect, [System.Drawing.Imaging.ImageLockMode]::ReadOnly, [System.Drawing.Imaging.PixelFormat]::Format32bppArgb)
  $bytes = New-Object byte[] ($data.Stride * $bmp.Height)
  [System.Runtime.InteropServices.Marshal]::Copy($data.Scan0, $bytes, 0, $bytes.Length)
  $bmp.UnlockBits($data)
  $size = "$($bmp.Width)x$($bmp.Height)"
  $bmp.Dispose()
  return @{ Bytes = $bytes; Size = $size }
}

$failed = $false
foreach ($file in Get-ChildItem (Join-Path $A "*.png")) {
  $other = Join-Path $B $file.Name
  if (-not (Test-Path $other)) { "MISSING  $($file.Name)"; $failed = $true; continue }
  $p = Read-Pixels $file.FullName
  $q = Read-Pixels $other
  if ($p.Size -ne $q.Size) { "SIZE     $($file.Name) $($p.Size) vs $($q.Size)"; $failed = $true; continue }
  $max = 0; $count = 0
  for ($i = 0; $i -lt $p.Bytes.Length; $i++) {
    $d = [math]::Abs([int]$p.Bytes[$i] - [int]$q.Bytes[$i])
    if ($d -gt 0) { $count++; if ($d -gt $max) { $max = $d } }
  }
  $status = if ($max -le $Tolerance) { "OK      " } else { "DIFFERS "; $failed = $true }
  "$status $($file.Name): $count channel values differ, max $max/255"
}
if ($failed) { exit 1 }
