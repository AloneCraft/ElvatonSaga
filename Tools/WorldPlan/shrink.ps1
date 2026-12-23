Add-Type -AssemblyName System.Drawing
$d=Join-Path (Resolve-Path (Join-Path $PSScriptRoot '..\..')).Path 'Work\WorldPlan'; $s=[Drawing.Image]::FromFile("$d\w2_map.png")
$enc=[Drawing.Imaging.ImageCodecInfo]::GetImageEncoders()|?{$_.MimeType -eq 'image/jpeg'}; $ep=New-Object Drawing.Imaging.EncoderParameters 1; $ep.Param[0]=New-Object Drawing.Imaging.EncoderParameter ([Drawing.Imaging.Encoder]::Quality),([long]90)
function Cut($n,$x,$y,$w,$o){ $b=New-Object Drawing.Bitmap $o,$o; $g=[Drawing.Graphics]::FromImage($b); $g.InterpolationMode='HighQualityBicubic'; $g.DrawImage($s,(New-Object Drawing.Rectangle 0,0,$o,$o),(New-Object Drawing.Rectangle $x,$y,$w,$w),[Drawing.GraphicsUnit]::Pixel); if($n -like '*.jpg'){ $b.Save("$d\$n",$enc,$ep) } else { $b.Save("$d\$n") }; $g.Dispose(); $b.Dispose() }
Cut 'w2_map_small.jpg' 0 0 4096 2400
Cut 'w2_cut_se.jpg' 2000 2000 2000 1500
$s.Dispose()
