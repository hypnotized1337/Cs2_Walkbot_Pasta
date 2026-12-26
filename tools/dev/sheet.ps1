# Puts several menu images on one sheet, two per row, so a whole page set can be looked over at once.
#   sheet.ps1 -Dir <folder with png files> -Out <sheet.png> -Names tab-5-0,tab-5-1
param([string]$Dir, [string]$Out, [string]$Names)
$ErrorActionPreference = 'Stop'
Add-Type -AssemblyName System.Drawing
$list = $Names -split ','
$width = 800; $height = 680
$sheet = New-Object Drawing.Bitmap ($width * 2), ($height * [math]::Ceiling($list.Count / 2))
$canvas = [Drawing.Graphics]::FromImage($sheet)
$canvas.InterpolationMode = 'HighQualityBicubic'
for ($i = 0; $i -lt $list.Count; $i++) {
    $image = [Drawing.Image]::FromFile((Join-Path $Dir "$($list[$i]).png"))
    $scale = [math]::Min($width / $image.Width, $height / $image.Height)
    $canvas.DrawImage($image, ($i % 2) * $width, [int][math]::Floor($i / 2) * $height,
        [int]($image.Width * $scale), [int]($image.Height * $scale))
    $image.Dispose()
}
$sheet.Save($Out)
$canvas.Dispose(); $sheet.Dispose()
