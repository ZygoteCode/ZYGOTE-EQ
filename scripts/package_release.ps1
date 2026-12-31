<#
.SYNOPSIS
    Packages the Release build into distributable archives under dist/.

.DESCRIPTION
    Produces, for version X.Y.Z:
      ZYGOTE-EQ-vX.Y.Z-windows-x64-VST3.zip        "ZYGOTE EQ.vst3" bundle + LICENSE + notices + INSTALL.txt
      ZYGOTE-EQ-vX.Y.Z-windows-x64-Standalone.zip  "ZYGOTE EQ.exe" + LICENSE + notices + INSTALL.txt
      SHA256SUMS.txt
    The version is read from the top-level CMakeLists.txt and checked against the VST3 moduleinfo.json.
#>
$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent $PSScriptRoot

$cmake = Get-Content (Join-Path $root 'CMakeLists.txt') -Raw
if ($cmake -notmatch 'VERSION\s+(\d+\.\d+\.\d+)') { throw 'Cannot read the project version from CMakeLists.txt' }
$version = $matches[1]

$art = Join-Path $root 'build\release\Source\ZygoteEQ_artefacts\Release'
$vst3 = Join-Path $art 'VST3\ZYGOTE EQ.vst3'
$exe = Join-Path $art 'Standalone\ZYGOTE EQ.exe'
foreach ($p in @($vst3, $exe)) { if (-not (Test-Path $p)) { throw "Missing build artefact: $p (run scripts\build.ps1 first)" } }

$moduleInfo = Get-Content (Join-Path $vst3 'Contents\Resources\moduleinfo.json') -Raw
if ($moduleInfo -notmatch [regex]::Escape("""Version"": ""$version""")) { throw "moduleinfo.json does not report version $version" }

$dist = Join-Path $root 'dist'
if (Test-Path $dist) { Remove-Item -Recurse -Force $dist }
New-Item -ItemType Directory -Path $dist | Out-Null

$install = @"
ZYGOTE EQ $version - the equalizer you play on the graph
https://github.com/ZygoteCode/ZYGOTE-EQ

VST3 installation (Windows 10/11 x64)
1. Copy the whole "ZYGOTE EQ.vst3" folder to
   C:\Program Files\Common Files\VST3\
   (administrator rights are required for that folder).
2. Rescan plug-ins in your host. The plug-in appears as "ZYGOTE EQ" by "ZygoteCode",
   category Fx | EQ.

Standalone
Run "ZYGOTE EQ.exe" and choose the audio device in its settings.

First steps
Double-click on the graph: a new band. Drag it, turn the wheel for its width, right-click for
the round menu, drop it outside the window to remove it. Alt + pull the curve: a band that moves
with the music. Advise, below the graph, listens and proposes. H shows all the gestures.

Notes
- Sessions of 0.7.0 sound the same, bit for bit. Those of versions 0.1 to 0.6 open as free bands with
  the same curve; automation of the old faders has nothing to drive any more.
- The picture uses OpenGL 3.2; without it the processor draws it.
- See the README and CHANGELOG on GitHub for features, measurements and known limitations.
- The binaries are not code-signed. No Visual C++ redistributable is required.
- Licence: GNU Affero General Public License v3.0 (LICENSE). The complete corresponding source code
  is available at https://github.com/ZygoteCode/ZYGOTE-EQ (tag v$version).
  Third-party components: THIRD_PARTY_NOTICES.md.
"@

function New-Package ([string]$name, [string[]]$items) {
    $stage = Join-Path $dist "stage-$name"
    New-Item -ItemType Directory -Path $stage | Out-Null
    foreach ($i in $items) { Copy-Item -Recurse -Path $i -Destination $stage }
    Copy-Item (Join-Path $root 'LICENSE') $stage
    Copy-Item (Join-Path $root 'THIRD_PARTY_NOTICES.md') $stage
    Set-Content -Path (Join-Path $stage 'INSTALL.txt') -Value $install -Encoding ascii
    $zip = Join-Path $dist "ZYGOTE-EQ-v$version-windows-x64-$name.zip"
    # bsdtar (tar.exe, built into Windows 10/11) writes standard '/' separators; Compress-Archive and
    # ZipFile in Windows PowerShell 5.1 (.NET Framework) write '\', which is not ZIP-conformant.
    $names = @(Get-ChildItem $stage | ForEach-Object { $_.Name })
    & "$env:SystemRoot\System32\tar.exe" -a -c -f $zip -C $stage @names
    if ($LASTEXITCODE -ne 0) { throw "tar failed for $zip" }
    Remove-Item -Recurse -Force $stage
    return $zip
}

$zips = @(
    (New-Package 'VST3' @($vst3)),
    (New-Package 'Standalone' @($exe))
)

$sums = foreach ($z in $zips) { '{0}  {1}' -f (Get-FileHash -Algorithm SHA256 $z).Hash.ToLower(), (Split-Path -Leaf $z) }
[IO.File]::WriteAllText((Join-Path $dist 'SHA256SUMS.txt'), ($sums -join "`n") + "`n") # plain line ends, so sha256sum -c reads it

Write-Host "Packaged ZYGOTE EQ ${version}:"
Get-ChildItem $dist | ForEach-Object { '{0,-52} {1,10:N0} bytes' -f $_.Name, $_.Length }
