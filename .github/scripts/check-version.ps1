# Checks the version stamped into the built Windows artifacts. -Tag is empty for a dev build.
param([string]$Tag = '', [string]$BuildDir = 'build')
$ErrorActionPreference = 'Stop'

$want = if ($Tag) { $Tag -replace '^v' } else { '0.1.0' }
$parts = @($want.Split('.'))
while ($parts.Count -lt 4) { $parts += '0' }
$wantFile = $parts -join '.'
$failed = $false

function Assert-Version($what, $got, $expected) {
    Write-Host "$what = $got"
    if ($got -ne $expected) { Write-Host "  expected $expected"; $script:failed = $true }
}

foreach ($target in @(@('FractalArp', 'Fractal Arp'), @('FractalArpMidi', 'Fractal Arp MIDI'))) {
    $dir, $name = $target
    $release = "$BuildDir/${dir}_artefacts/Release"
    $binaries = @("$release/VST3/$name.vst3/Contents/x86_64-win/$name.vst3")
    if ($dir -eq 'FractalArp') { $binaries += "$release/Standalone/$name.exe" }
    foreach ($binary in $binaries) {
        $info = (Get-Item -LiteralPath $binary).VersionInfo
        $file = $info.FileMajorPart, $info.FileMinorPart, $info.FileBuildPart, $info.FilePrivatePart -join '.'
        Assert-Version "$binary FileVersion (number)" $file $wantFile
        Assert-Version "$binary FileVersion (string)" $info.FileVersion.Trim() $want
        Assert-Version "$binary ProductVersion" $info.ProductVersion.Trim() $want
    }
    # juce_vst3_helper writes this from the built plugin's factory: Classes[].Version is what hosts read.
    $json = Get-Content -Raw -LiteralPath "$release/VST3/$name.vst3/Contents/Resources/moduleinfo.json"
    $json = $json -replace ',(\s*[\]}])', '$1' | ConvertFrom-Json
    Assert-Version "$name moduleinfo Version" $json.Version $want
    foreach ($class in $json.Classes) { Assert-Version "$name VST3 class '$($class.Category)'" $class.Version $want }
}
if ($failed) { throw 'stamped version mismatch' }
