# icon.ps1 -- the icon Windows shows for a file, as PNG bytes, for the
# smoke and installer tests to compare. Dot-source it.

Add-Type -AssemblyName System.Drawing

function IconPicture([string]$path) {
    $icon = [System.Drawing.Icon]::ExtractAssociatedIcon($path)
    $stream = New-Object System.IO.MemoryStream
    $icon.ToBitmap().Save($stream, [System.Drawing.Imaging.ImageFormat]::Png)
    return ,$stream.ToArray()
}

function SamePicture([byte[]]$a, [byte[]]$b) {
    return [System.Linq.Enumerable]::SequenceEqual($a, $b)
}
