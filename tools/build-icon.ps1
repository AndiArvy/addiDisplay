param([Parameter(Mandatory=$true)][string]$OutputPath)
$ErrorActionPreference='Stop'
Add-Type -AssemblyName PresentationCore,WindowsBase
$root=Split-Path $PSScriptRoot -Parent
$source=[System.Windows.Media.Imaging.BitmapImage]::new()
$source.BeginInit()
$source.CacheOption=[System.Windows.Media.Imaging.BitmapCacheOption]::OnLoad
$source.UriSource=[Uri](Join-Path $root 'image\logo.png')
$source.EndInit()
$source.Freeze()

# Package the supplied artwork as a multi-resolution Windows icon.
# PNG frames preserve its colors without introducing an imaging dependency.
$sizes=@(16,20,24,32,40,48,64,128,256)
$frames=foreach($size in $sizes){
    $visual=[System.Windows.Media.DrawingVisual]::new()
    [System.Windows.Media.RenderOptions]::SetBitmapScalingMode($visual,[System.Windows.Media.BitmapScalingMode]::HighQuality)
    $drawing=$visual.RenderOpen()
    try {
        $scale=[Math]::Min($size/$source.PixelWidth,$size/$source.PixelHeight)
        $width=$source.PixelWidth*$scale;$height=$source.PixelHeight*$scale
        $drawing.DrawImage($source,[System.Windows.Rect]::new(($size-$width)/2,($size-$height)/2,$width,$height))
    } finally {$drawing.Close()}
    $bitmap=[System.Windows.Media.Imaging.RenderTargetBitmap]::new($size,$size,96,96,[System.Windows.Media.PixelFormats]::Pbgra32)
    $bitmap.Render($visual)
    $encoder=[System.Windows.Media.Imaging.PngBitmapEncoder]::new()
    $encoder.Frames.Add([System.Windows.Media.Imaging.BitmapFrame]::Create($bitmap))
    $memory=[System.IO.MemoryStream]::new()
    try {$encoder.Save($memory);[pscustomobject]@{Size=$size;Bytes=$memory.ToArray()}} finally {$memory.Dispose()}
}
$destination=[System.IO.Path]::GetFullPath($OutputPath)
New-Item -ItemType Directory -Force (Split-Path $destination -Parent) | Out-Null
$stream=[System.IO.File]::Create($destination)
$writer=[System.IO.BinaryWriter]::new($stream)
try {
    $writer.Write([uint16]0);$writer.Write([uint16]1);$writer.Write([uint16]$frames.Count)
    $offset=6+16*$frames.Count
    foreach($frame in $frames){
        $dimension=if($frame.Size -eq 256){0}else{$frame.Size}
        $writer.Write([byte]$dimension);$writer.Write([byte]$dimension)
        $writer.Write([byte]0);$writer.Write([byte]0)
        $writer.Write([uint16]1);$writer.Write([uint16]32)
        $writer.Write([uint32]$frame.Bytes.Length);$writer.Write([uint32]$offset)
        $offset+=$frame.Bytes.Length
    }
    foreach($frame in $frames){$writer.Write([byte[]]$frame.Bytes)}
} finally {$writer.Dispose();$stream.Dispose()}
Write-Output "Windows icon: $destination"
