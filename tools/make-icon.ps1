# Development-only asset generator; the application embeds the resulting ICO.
Add-Type -AssemblyName System.Drawing
$ErrorActionPreference = 'Stop'
$sizes = @(16, 20, 24, 28, 32, 40, 48, 64, 96, 128, 256)
$frames = @()
foreach ($size in $sizes) {
    $factor = 4
    $canvas = New-Object System.Drawing.Bitmap ($size * $factor), ($size * $factor)
    $drawing = [System.Drawing.Graphics]::FromImage($canvas)
    $drawing.Clear([System.Drawing.Color]::Transparent)
    $drawing.SmoothingMode = [System.Drawing.Drawing2D.SmoothingMode]::AntiAlias
    $drawing.ScaleTransform(($size * $factor / 100.0), ($size * $factor / 100.0))
    $red = [System.Drawing.ColorTranslator]::FromHtml('#E25454')
    $ink = [System.Drawing.ColorTranslator]::FromHtml('#374957')
    $dial = New-Object System.Drawing.SolidBrush ([System.Drawing.Color]::FromArgb(255, 252, 253, 253))
    $drawing.FillEllipse($dial, 8, 8, 84, 84)
    $ring = New-Object System.Drawing.Pen $red, 8
    $ring.StartCap = [System.Drawing.Drawing2D.LineCap]::Round
    $drawing.DrawArc($ring, 8, 8, 84, 84, -85, 310)
    # A solid arrowhead remains recognizable at tray/title-bar sizes.
    $arrow = New-Object System.Drawing.SolidBrush $red
    $points = [System.Drawing.PointF[]]@(
        [System.Drawing.PointF]::new(10, 9),
        [System.Drawing.PointF]::new(10, 36),
        [System.Drawing.PointF]::new(36, 36)
    )
    $drawing.FillPolygon($arrow, $points)
    $hands = New-Object System.Drawing.Pen $ink, 7
    $hands.StartCap = [System.Drawing.Drawing2D.LineCap]::Round
    $hands.EndCap = [System.Drawing.Drawing2D.LineCap]::Round
    $drawing.DrawLine($hands, 50, 51, 65, 27)
    $drawing.DrawLine($hands, 50, 51, 65, 67)
    $center = New-Object System.Drawing.SolidBrush $ink
    $drawing.FillEllipse($center, 45, 46, 10, 10)
    if ($size -ge 32) {
        $dots = New-Object System.Drawing.SolidBrush ([System.Drawing.ColorTranslator]::FromHtml('#C7D1D8'))
        foreach ($p in @(@(50, 20), @(80, 50), @(50, 80), @(20, 50))) {
            $drawing.FillEllipse($dots, ($p[0] - 2), ($p[1] - 2), 4, 4)
        }
        $dots.Dispose()
    }
    if ($size -le 32) {
        # Optical small-size variant: a complete ring and two clear hands.
        # Pixel-sized strokes survive Explorer's 16/20/24 px list views.
        $drawing.Clear([System.Drawing.Color]::Transparent)
        $drawing.ResetTransform()
        $drawing.ScaleTransform($factor, $factor)
        $edge = [single]0.5
        $diameter = [single]($size - 1)
        $thickness = [single][Math]::Max(2, [Math]::Round($size * 0.105))
        $drawing.FillEllipse($arrow, $edge, $edge, $diameter, $diameter)
        $inner = [single]($edge + $thickness)
        $inside = [single]($diameter - 2 * $thickness)
        $drawing.FillEllipse($dial, $inner, $inner, $inside, $inside)
        $mid = [single]($size / 2)
        $hands.Width = [single][Math]::Max(1.6, [Math]::Round($size * 0.085))
        $drawing.DrawLine($hands, $mid, $mid, $mid, [single][Math]::Round($size * 0.28))
        $drawing.DrawLine($hands, $mid, $mid, [single][Math]::Round($size * 0.68), [single][Math]::Round($size * 0.64))
    }
    $small = New-Object System.Drawing.Bitmap $size, $size
    $output = [System.Drawing.Graphics]::FromImage($small)
    $output.InterpolationMode = [System.Drawing.Drawing2D.InterpolationMode]::HighQualityBicubic
    $output.PixelOffsetMode = [System.Drawing.Drawing2D.PixelOffsetMode]::HighQuality
    $output.DrawImage($canvas, 0, 0, $size, $size)
    $stream = New-Object System.IO.MemoryStream
    $small.Save($stream, [System.Drawing.Imaging.ImageFormat]::Png)
    $frames += ,$stream.ToArray()
    foreach ($resource in @($stream, $output, $small, $center, $hands, $arrow, $ring, $dial, $drawing, $canvas)) { $resource.Dispose() }
}
$target = Join-Path (Split-Path $PSScriptRoot -Parent) 'icon.ico'
$file = [System.IO.File]::Create($target)
$writer = New-Object System.IO.BinaryWriter $file
try {
    $writer.Write([uint16]0); $writer.Write([uint16]1); $writer.Write([uint16]$sizes.Count)
    $offset = 6 + 16 * $sizes.Count
    for ($i = 0; $i -lt $sizes.Count; $i++) {
        $dimension = if ($sizes[$i] -eq 256) { 0 } else { $sizes[$i] }
        $writer.Write([byte]$dimension); $writer.Write([byte]$dimension)
        $writer.Write([byte]0); $writer.Write([byte]0)
        $writer.Write([uint16]1); $writer.Write([uint16]32)
        $writer.Write([uint32]$frames[$i].Length); $writer.Write([uint32]$offset)
        $offset += $frames[$i].Length
    }
    foreach ($frame in $frames) { $writer.Write([byte[]]$frame) }
} finally { $writer.Dispose(); $file.Dispose() }
Write-Output "Generated $target ($((Get-Item $target).Length) bytes)"
