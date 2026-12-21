# Геометрия взята из makeIcon в tray.cpp. Растрируем каждый размер отдельно.
$ErrorActionPreference='Stop'
Add-Type -AssemblyName System.Drawing
function Add-RoundedBox($Graphics,$Color,$X,$Y,$Width,$Height,$Radius) {
    $path=New-Object System.Drawing.Drawing2D.GraphicsPath
    $brush=New-Object System.Drawing.SolidBrush $Color
    try {
        $d=$Radius*2
        $path.AddArc($X,$Y,$d,$d,180,90)
        $path.AddArc(($X+$Width-$d),$Y,$d,$d,270,90)
        $path.AddArc(($X+$Width-$d),($Y+$Height-$d),$d,$d,0,90)
        $path.AddArc($X,($Y+$Height-$d),$d,$d,90,90)
        $path.CloseFigure()
        $Graphics.FillPath($brush,$path)
    } finally { $path.Dispose(); $brush.Dispose() }
}
$sizes=16,20,24,32,40,48,64,96,128,256
$accent=[Drawing.Color]::FromArgb(57,212,176)
$dark=[Drawing.Color]::FromArgb(16,38,58)
$images=New-Object 'System.Collections.Generic.List[byte[]]'
foreach ($size in $sizes) {
    $image=New-Object Drawing.Bitmap $size,$size
    $canvas=[Drawing.Graphics]::FromImage($image)
    $stream=New-Object IO.MemoryStream
    try {
        $canvas.SmoothingMode='AntiAlias'
        $canvas.ScaleTransform(($size/64),($size/64))
        Add-RoundedBox $canvas $accent 1 7 62 44 10
        Add-RoundedBox $canvas $dark 7 13 50 32 6
        Add-RoundedBox $canvas $accent 18 54 28 6 3
        $image.Save($stream,[Drawing.Imaging.ImageFormat]::Png)
        $images.Add($stream.ToArray())
    } finally { $stream.Dispose(); $canvas.Dispose(); $image.Dispose() }
}
$file=[IO.File]::Create((Join-Path $PSScriptRoot 'Jarvis.ico'))
$writer=New-Object IO.BinaryWriter $file
try {
    $writer.Write([uint16]0); $writer.Write([uint16]1); $writer.Write([uint16]$sizes.Count)
    $offset=6+16*$sizes.Count
    for ($i=0;$i -lt $sizes.Count;$i++) {
        $side=[byte]($sizes[$i]%256)
        $writer.Write($side); $writer.Write($side); $writer.Write([uint16]0)
        $writer.Write([uint16]1); $writer.Write([uint16]32)
        $writer.Write([int]$images[$i].Length); $writer.Write([int]$offset)
        $offset+=$images[$i].Length
    }
    foreach ($bytes in $images) { $writer.Write([byte[]]$bytes) }
} finally { $writer.Dispose(); $file.Dispose() }
