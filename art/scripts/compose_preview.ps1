# P5X — Copyright (c) 2026 Jeet Patel. Licensed under GPL-3.0-or-later.
#
# Review aid for the art pipeline (13-art-pipeline.md): composites the rendered panel with one
# frame of every knob, button, wheel and key strip at its art/layout.json position, the way the
# editor will draw them. Some knobs get assorted angles and a few buttons are lit so every state
# shows. Code-drawn overlays (display digits, CPU, gear, MIDI light) are not included.
#   powershell -ExecutionPolicy Bypass -File art/scripts/compose_preview.ps1 -Scale 2 -Out build/preview/mockup_2x.png

param([int]$Scale = 1, [string]$Out = "build/preview/mockup.png", [string]$Dir = "")
Add-Type -AssemblyName System.Drawing

$root = Resolve-Path (Join-Path $PSScriptRoot "..\..")
$dir = if ($Dir) { $Dir } else { Join-Path $root "Resources\ui\${Scale}x" }
$L = Get-Content (Join-Path $root "art\layout.json") -Raw | ConvertFrom-Json
$outPath = if ([System.IO.Path]::IsPathRooted($Out)) { $Out } else { Join-Path $root $Out }
New-Item -ItemType Directory -Force (Split-Path $outPath) | Out-Null

$panel = [System.Drawing.Bitmap]::FromFile((Join-Path $dir "panel.png"))
$canvas = New-Object System.Drawing.Bitmap $panel.Width, $panel.Height
$g = [System.Drawing.Graphics]::FromImage($canvas)
$g.DrawImage($panel, 0, 0, $panel.Width, $panel.Height)
$img = @{}
foreach ($n in 'knob','knob_alt','button','wheel_pitch','wheel_mod','key_white','key_black') {
  $img[$n] = [System.Drawing.Bitmap]::FromFile((Join-Path $dir "$n.png"))
}

function Draw-Frame($name, $fw, $fh, $frame, $x, $y) {
  $s = $Scale
  $src = New-Object System.Drawing.Rectangle 0, ($frame * $fh * $s), ($fw * $s), ($fh * $s)
  $dst = New-Object System.Drawing.Rectangle ([int][math]::Round($x * $s)), ([int][math]::Round($y * $s)), ($fw * $s), ($fh * $s)
  $g.DrawImage($img[$name], $dst, $src, [System.Drawing.GraphicsUnit]::Pixel)
}

$lit = @('osc_a_saw','osc_b_saw','osc_b_kbd','lfo_shape#triangle','perf_velocity','perf_aftertouch','wm_dest_freq_a')
$i = 0
foreach ($c in $L.controls) {
  if ($c.type -eq 'knob' -or $c.type -eq 'knob_alt') {
    Draw-Frame $c.type 60 60 (($i * 37) % 128) ($c.x - 30) ($c.y - 30)
  } else {
    $f = 0; if ($lit -contains $c.id) { $f = 1 }; if ($c.id -eq 'flt_kbd') { $f = 2 }
    Draw-Frame 'button' 25 39 $f ($c.x - 12.5) ($c.y - 19.5)
  }
  $i++
}
foreach ($a in $L.areas) {
  if ('preset_prev','preset_next','preset_save','debug' -contains $a.id) { Draw-Frame 'button' 25 39 0 $a.x $a.y }
  if ($a.id -eq 'wheel_pitch') { Draw-Frame 'wheel_pitch' 36 189 32 $a.x $a.y }
  if ($a.id -eq 'wheel_mod') { Draw-Frame 'wheel_mod' 36 189 10 $a.x $a.y }
}
foreach ($k in $L.keys.white) { Draw-Frame 'key_white' 42 325 0 $k.x $k.y }
foreach ($k in $L.keys.black) { Draw-Frame 'key_black' 23 180 0 $k.x $k.y }

$canvas.Save($outPath, [System.Drawing.Imaging.ImageFormat]::Png)
"mockup $($canvas.Width)x$($canvas.Height) -> $outPath"
