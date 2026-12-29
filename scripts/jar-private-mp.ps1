# SPDX-License-Identifier: GPL-2.0-only
# A local code-only candidate uses the existing MP data and dependencies.
# No game directory, data preparation, deployment or release retention here.
function New-JarPrivateMPPackage {
    [CmdletBinding()]
    param([string]$Root, [version]$Version, [string]$BuildId,
          [string]$Configuration, [string[]]$Modules)

    $head = & git -C $Root rev-parse --verify HEAD
    if ($LASTEXITCODE) { throw 'Cannot identify the candidate source.' }
    $changes = & git -C $Root status --porcelain
    if ($LASTEXITCODE) { throw 'Cannot check the candidate source.' }
    $binaryRoot = Join-Path $Root "build\jar\$Configuration"
    $output = Join-Path $Root "build\private-mp\$Version-$BuildId"
    $runtime = Join-Path $output 'JediAcademyRemixedMP'
    $symbols = Join-Path $output 'symbols'
    New-Item -ItemType Directory -Path $output -ErrorAction Stop | Out-Null
    New-Item -ItemType Directory -Path $runtime, $symbols -ErrorAction Stop | Out-Null

    foreach ($module in $Modules) {
        $extension = if ($module -like 'jar_*.x86_64') { '.exe' } else { '.dll' }
        Copy-Item -LiteralPath (Join-Path $binaryRoot ($module + $extension)) -Destination $runtime
        Copy-Item -LiteralPath (Join-Path $binaryRoot ($module + '.pdb')) -Destination $symbols
    }
    $notices = @{
        'LICENSE.txt' = 'LICENSE.txt'
        'Box3D-LICENSE.txt' = 'lib\box3d\LICENSE'
        'Box3D-SOURCE.json' = 'lib\box3d\SOURCE.json'
        'JAR-renderer-notices.txt' = 'docs\JAR-renderer-notices.txt'
        'SDL2-license.txt' = 'lib\SDL2\include\SDL_copying.h'
    }
    foreach ($name in $notices.Keys) {
        Copy-Item -LiteralPath (Join-Path $Root $notices[$name]) -Destination (Join-Path $runtime $name)
    }
    [ordered]@{
        Schema = 1
        Kind = 'Private MP binaries'
        Requires = 'Existing JA:R multiplayer data and runtime dependencies'
        Version = "$Version"
        BuildId = $BuildId
        Configuration = $Configuration
        BuiltUtc = [DateTime]::UtcNow.ToString('o')
        GitHead = "$head"
        SourceDirty = [bool]$changes
    } | ConvertTo-Json | Set-Content -LiteralPath (Join-Path $runtime 'build-info.json') -Encoding UTF8
    $hashes = Get-ChildItem -LiteralPath $runtime -File | Sort-Object Name | ForEach-Object {
        '{0}  {1}' -f (Get-FileHash -LiteralPath $_.FullName -Algorithm SHA256).Hash.ToLowerInvariant(), $_.Name
    }
    Set-Content -LiteralPath (Join-Path $runtime 'JAR-SHA256SUMS.txt') -Value $hashes -Encoding ascii
    $zip = Join-Path $output "JediAcademyRemixedMP-$Version-$BuildId-binaries.zip"
    Compress-Archive -LiteralPath $runtime -DestinationPath $zip
    Write-Host "JA:R private MP binaries: $zip"
    Write-Host "JA:R matching symbols: $symbols"
}
