# Fabrique res/ds-launcher.ico : deux écrans façon DS sur fond sombre, aux couleurs de l'interface.
# Le fichier .ico contient plusieurs tailles (16 à 256 px) : BMP 32 bits, et PNG pour 256 px.
# Usage : powershell -ExecutionPolicy Bypass -File tools\make-icon.ps1
Add-Type -AssemblyName System.Drawing

$root = Split-Path -Parent $PSScriptRoot
$out = Join-Path $root 'res\ds-launcher.ico'
New-Item -ItemType Directory -Force (Split-Path $out) | Out-Null

function New-RoundedRect([float]$x, [float]$y, [float]$w, [float]$h, [float]$r) {
    $p = New-Object System.Drawing.Drawing2D.GraphicsPath
    $d = 2 * $r
    $p.AddArc($x, $y, $d, $d, 180, 90)
    $p.AddArc($x + $w - $d, $y, $d, $d, 270, 90)
    $p.AddArc($x + $w - $d, $y + $h - $d, $d, $d, 0, 90)
    $p.AddArc($x, $y + $h - $d, $d, $d, 90, 90)
    $p.CloseFigure()
    return $p
}

# Une image carrée de n pixels, renvoyée en PNG (tableau d'octets)
function New-IconPng([int]$n) {
    $bmp = New-Object System.Drawing.Bitmap $n, $n
    $g = [System.Drawing.Graphics]::FromImage($bmp)
    $g.SmoothingMode = [System.Drawing.Drawing2D.SmoothingMode]::AntiAlias
    $g.Clear([System.Drawing.Color]::Transparent)
    $bg = [System.Drawing.Color]::FromArgb(27, 30, 38)      # #1b1e26 : fond de l'en-tête
    $accent = [System.Drawing.Color]::FromArgb(255, 90, 95) # #ff5a5f : couleur d'accent
    $light = [System.Drawing.Color]::FromArgb(232, 234, 240) # #e8eaf0 : texte clair
    $g.FillPath((New-Object System.Drawing.SolidBrush $bg), (New-RoundedRect 0 0 $n $n ($n * 0.2)))
    # Écran du haut (accent) et écran du bas (clair), séparés par la charnière
    $sx = $n * 0.2; $sw = $n * 0.6; $r = [Math]::Max(1, $n * 0.05)
    $g.FillPath((New-Object System.Drawing.SolidBrush $accent), (New-RoundedRect $sx ($n * 0.12) $sw ($n * 0.34) $r))
    $g.FillPath((New-Object System.Drawing.SolidBrush $light), (New-RoundedRect $sx ($n * 0.54) $sw ($n * 0.34) $r))
    $g.Dispose()
    $ms = New-Object System.IO.MemoryStream
    if ($n -ge 256) {
        # 256 px : PNG (format prévu pour les grandes tailles depuis Windows Vista)
        $bmp.Save($ms, [System.Drawing.Imaging.ImageFormat]::Png)
    } else {
        # Petites tailles : BMP 32 bits classique, lu par tous les outils.
        # En-tête BITMAPINFOHEADER (hauteur doublée : image + masque), pixels BGRA de bas en haut,
        # puis masque de transparence à zéro (la transparence est dans le canal alpha).
        $bw = New-Object System.IO.BinaryWriter $ms
        $maskRow = [int]([Math]::Ceiling($n / 32.0) * 4)
        $bw.Write([UInt32]40); $bw.Write([Int32]$n); $bw.Write([Int32](2 * $n))
        $bw.Write([UInt16]1); $bw.Write([UInt16]32); $bw.Write([UInt32]0)
        $bw.Write([UInt32]($n * $n * 4 + $maskRow * $n))
        $bw.Write([Int32]0); $bw.Write([Int32]0); $bw.Write([UInt32]0); $bw.Write([UInt32]0)
        for ($y = $n - 1; $y -ge 0; $y--) {
            for ($x = 0; $x -lt $n; $x++) {
                $c = $bmp.GetPixel($x, $y)
                $bw.Write([byte]$c.B); $bw.Write([byte]$c.G); $bw.Write([byte]$c.R); $bw.Write([byte]$c.A)
            }
        }
        $bw.Write((New-Object byte[] ($maskRow * $n)))
        $bw.Flush()
    }
    $bmp.Dispose()
    return , $ms.ToArray()
}

# Format .ico : en-tête (6 octets), une entrée de 16 octets par taille, puis les images
$sizes = 16, 24, 32, 48, 64, 128, 256
$images = foreach ($s in $sizes) { , (New-IconPng $s) }
$fs = [System.IO.File]::Create($out)
$w = New-Object System.IO.BinaryWriter $fs
$w.Write([UInt16]0); $w.Write([UInt16]1); $w.Write([UInt16]$sizes.Count)
$offset = 6 + 16 * $sizes.Count
for ($i = 0; $i -lt $sizes.Count; $i++) {
    $s = $sizes[$i]; $len = $images[$i].Length
    $w.Write([byte]($s % 256)); $w.Write([byte]($s % 256))  # 0 veut dire 256
    $w.Write([byte]0); $w.Write([byte]0)                     # palette, réservé
    $w.Write([UInt16]1); $w.Write([UInt16]32)                # plans, bits par pixel
    $w.Write([UInt32]$len); $w.Write([UInt32]$offset)
    $offset += $len
}
foreach ($img in $images) { $w.Write($img) }
$w.Close()
"Icône écrite : $out"
