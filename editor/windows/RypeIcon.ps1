function New-RypeIcon([string]$Source, [string]$Destination) {
    Add-Type -AssemblyName PresentationCore
    # ICO directory followed by one transparent PNG per display size.
    $sizes = 16, 20, 24, 32, 40, 48, 64, 128, 256
    $output = [IO.MemoryStream]::new()
    $writer = [IO.BinaryWriter]::new($output)
    try {
        $writer.Write([uint16]0)
        $writer.Write([uint16]1)
        $writer.Write([uint16]$sizes.Count)
        $offset = 6 + 16 * $sizes.Count
        foreach ($size in $sizes) {
            $image = [Windows.Media.Imaging.BitmapImage]::new()
            $image.BeginInit()
            $image.CacheOption = [Windows.Media.Imaging.BitmapCacheOption]::OnLoad
            $image.UriSource = [Uri]::new($Source)
            $image.DecodePixelWidth = $size
            $image.EndInit()
            if ($image.PixelHeight -ne $size) { throw 'RYPE.png must be square.' }
            $encoder = [Windows.Media.Imaging.PngBitmapEncoder]::new()
            $encoder.Frames.Add([Windows.Media.Imaging.BitmapFrame]::Create($image))
            $entry = $output.Position
            $output.Position = $offset
            $encoder.Save($output)
            $length = $output.Position - $offset
            $output.Position = $entry
            # Zero encodes 256 pixels. The last two bytes are palette and reserved.
            $writer.Write([byte[]]@(($size % 256), ($size % 256), 0, 0))
            $writer.Write([uint16]1)
            $writer.Write([uint16]32)
            $writer.Write([uint32]$length)
            $writer.Write([uint32]$offset)
            $offset += $length
        }
        [void][IO.Directory]::CreateDirectory([IO.Path]::GetDirectoryName($Destination))
        [IO.File]::WriteAllBytes($Destination, $output.ToArray())
    } finally { $writer.Dispose() }
}
