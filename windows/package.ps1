# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 G30vamv and the Caravan4URecomp contributors. Part of a MODIFIED version of 4u-native by
# khorne-hub (https://github.com/khorne-hub/4u-native); see ADDITIONAL-TERMS and THIRD_PARTY_NOTICES.
#
# Makes the folder (and the zip) to give to people who want to play: the program, everything it needs to build the player's
# OWN code library from their OWN copy of the game with nothing to install (a portable Python; the compiler is downloaded
# once, checked against a SHA-256, on the first start), the licenses, the instructions and the complete corresponding source
# code the GPL requires. It never contains anything of the game: it is checked at the end.
# What is copied from the source tree (the source, the recompiler's files, the instructions) is what git tracks: a file that
# only lies in the folder (a private note, a log, something of the game) cannot get in. A release is made from a tree with
# nothing left to commit, so that the source is the one the programs were built from.
#
#   powershell -ExecutionPolicy Bypass -File windows\package.ps1 [-Mode release|test] [-OutDir <dir>] [-BuildDir <dir>]
#
# Mode release (the default): the program as a player gets it. Mode test: the same, with the frame-rate counter on, a
# performance log and the helper files to send results back.
param(
    [ValidateSet("release", "test")][string]$Mode = "release",
    [string]$OutDir = "",
    [string]$BuildDir = "",
    [string]$FidelityFxSdkDir = "",
    [string]$PlumeD3D12Dir = "",
    [string]$D3D12ShaderSdkDir = "",
    [string]$Version = "0.4.0"   # semantic versioning (semver.org); the zip and the tag of a release are named after it
)
$ErrorActionPreference = "Stop"
$source = $PSScriptRoot
$repo = Split-Path $source -Parent
$parent = Split-Path $repo -Parent
if (-not $OutDir) { $OutDir = Join-Path $parent "dist\package" }
if (-not $BuildDir) { $BuildDir = Join-Path $parent "build\release" }   # its own build folder: the release build rewrites the source paths, the test build (build\win) does not
$env:Path = [Environment]::GetEnvironmentVariable("Path", "Machine") + ";" + [Environment]::GetEnvironmentVariable("Path", "User")

# the tree, as git sees it
$changes = @(& git -C $repo status --porcelain --untracked-files=all)
if ($LASTEXITCODE -ne 0) { throw "git status failed: package.ps1 needs the source tree to be a git repository" }
if ($changes.Count -gt 0) {
    $list = "`n  " + ($changes -join "`n  ")
    if ($Mode -eq "release") { throw "a release is made from a tree with nothing left to commit:$list" }
    Write-Warning "test package from a tree with changes (a tracked file goes in as it is on disk; a file git does not track stays out):$list"
}
function Get-TrackedFiles([string]$under) {
    $files = @(& git -C $repo -c core.quotepath=off ls-files -- $under)
    if ($LASTEXITCODE -ne 0 -or $files.Count -eq 0) { throw "git lists no file under $under" }
    return $files
}
# copies those files into $to, each at its path without the first $skip characters
function Copy-TrackedFiles($files, [string]$to, [int]$skip = 0) {
    foreach ($file in $files) {
        $target = Join-Path $to $file.Substring($skip)
        New-Item -ItemType Directory -Force (Split-Path $target -Parent) | Out-Null
        Copy-Item -LiteralPath (Join-Path $repo $file) -Destination $target -Force
    }
}
# what is of the game, or made from it on a player's PC, by its name (the same list for the package and for its source zip)
function Test-GameFile([string]$name) {
    return ([IO.Path]::GetExtension($name) -in ".cia", ".3ds", ".cci", ".cxi", ".3dsx", ".romfs", ".mh4hdpk") -or
        ($name -in "code.bin", "exefs.bin", "exheader.bin", "romfs.bin", "icon.bin", "monster_names.txt", "item_names.txt", "source.txt") -or
        ($name -like "*_native.dll") -or ($name -like "*_native.so")
}

# the portable Python (the embeddable package of python.org; PSF license): downloaded once into deps\, kept by its SHA-256
$pythonVersion = "3.12.8"
$pythonUrl = "https://www.python.org/ftp/python/$pythonVersion/python-$pythonVersion-embed-amd64.zip"
$pythonSha256 = "8D3F33BE9EB810F23C102F08475AF2854E50484B8E4E06275E937BE61CE3D2FB"  # recorded at the first download
$pythonZip = Join-Path $parent "deps\python-$pythonVersion-embed-amd64.zip"
if (-not (Test-Path $pythonZip)) {
    New-Item -ItemType Directory -Force (Split-Path $pythonZip -Parent) | Out-Null
    Write-Host "downloading $pythonUrl"
    Invoke-WebRequest -Uri $pythonUrl -OutFile $pythonZip
}
if ((Get-FileHash $pythonZip -Algorithm SHA256).Hash -ne $pythonSha256) { throw "$pythonZip does not have the expected SHA-256" }

$name = "Caravan4URecomp-$Version-windows-x64" + $(if ($Mode -eq "test") { "-test" } else { "" })
$pkg = Join-Path $OutDir $name
if (Test-Path $pkg) { Remove-Item $pkg -Recurse -Force }
New-Item -ItemType Directory -Force $pkg | Out-Null

# Locate DirectX 12 and AMD FidelityFX SDK 1.1.4 dependencies (required for release packages)
if (-not $FidelityFxSdkDir) {
    $candidate = Join-Path $parent "deps\fidelityfx-1.1.4"
    if (Test-Path -LiteralPath (Join-Path $candidate "ffx-api\include\ffx_api\ffx_framegeneration.h")) { $FidelityFxSdkDir = $candidate }
}
if (-not $PlumeD3D12Dir) {
    $candidate = Join-Path $parent "deps\plume-d3d12"
    if (Test-Path -LiteralPath (Join-Path $candidate "plume_d3d12.cpp")) { $PlumeD3D12Dir = $candidate }
}
if (-not $D3D12ShaderSdkDir) {
    $candidates = @()
    if ($env:VULKAN_SDK) { $candidates += $env:VULKAN_SDK }
    $candidates += "C:\VulkanSDK\1.4.363.0"
    if (Test-Path "C:\VulkanSDK") {
        $candidates += @(Get-ChildItem "C:\VulkanSDK" -Directory | Sort-Object Name -Descending | ForEach-Object { $_.FullName })
    }
    foreach ($candidate in $candidates) {
        if ((Test-Path -LiteralPath (Join-Path $candidate "Include\dxc\dxcapi.h")) -and
            (Test-Path -LiteralPath (Join-Path $candidate "Bin\dxcompiler.dll"))) {
            $D3D12ShaderSdkDir = $candidate
            break
        }
    }
}
if ($Mode -eq "release" -and (-not $FidelityFxSdkDir -or -not $PlumeD3D12Dir -or -not $D3D12ShaderSdkDir)) {
    throw "Release packaging requires DirectX 12 and FidelityFX SDK dependencies (-FidelityFxSdkDir, -PlumeD3D12Dir, -D3D12ShaderSdkDir)."
}

# 1. the program, the DLLs, the licenses and a settings file (build.ps1 makes them)
$buildArgs = @("-BuildDir", $BuildDir, "-DistDir", $pkg, "-Release")
if ($FidelityFxSdkDir) { $buildArgs += @("-FidelityFxSdkDir", $FidelityFxSdkDir) }
if ($PlumeD3D12Dir) { $buildArgs += @("-PlumeD3D12Dir", $PlumeD3D12Dir) }
if ($D3D12ShaderSdkDir) { $buildArgs += @("-D3D12ShaderSdkDir", $D3D12ShaderSdkDir) }
& powershell -NoProfile -ExecutionPolicy Bypass -File (Join-Path $source "build.ps1") @buildArgs
if ($LASTEXITCODE -ne 0) { throw "build.ps1 failed" }

# 2. the two tools the setup needs besides the program (they come from the same build)
$cmake = (Get-Command cmake).Source
& $cmake --build $BuildDir --target mh4u_native_runner mh4n_vkprobe_tool
if ($LASTEXITCODE -ne 0) { throw "building the runner and the probe failed" }
$tools = Join-Path $pkg "game-tools"
$bin = Join-Path $tools "bin"
New-Item -ItemType Directory -Force $bin | Out-Null
Copy-Item (Join-Path $BuildDir "bin\mh4u_native_runner.exe") $bin -Force
Copy-Item (Join-Path $BuildDir "bin\mh4n_vkprobe.exe") $bin -Force
Copy-Item (Join-Path $BuildDir "bin\mh4n_hdpack.exe") $bin -Force  # the launcher converts the HD textures with it
$mingwBin = Split-Path (Get-Command clang).Source -Parent
$strip = Join-Path $mingwBin "llvm-strip.exe"
if (Test-Path $strip) {  # the debug information makes each program about 180 MB; the player does not need it
    foreach ($exe in (Join-Path $pkg "Caravan4URecomp.exe"), (Join-Path $bin "mh4u_native_runner.exe"), (Join-Path $bin "mh4n_vkprobe.exe"), (Join-Path $bin "mh4n_hdpack.exe")) {
        & $strip --strip-all $exe
    }
}
# the runner and the probe load the same runtime DLLs
foreach ($dll in "libc++.dll", "libunwind.dll", "libwinpthread-1.dll") { Copy-Item (Join-Path $pkg $dll) $bin -Force }

# 3. the portable Python that runs the recompiler, with its license
$py = Join-Path $tools "python"
Expand-Archive $pythonZip $py -Force
Copy-Item (Join-Path $py "LICENSE.txt") (Join-Path $pkg "LICENSES\PYTHON-LICENSE.txt") -Force

# 4. the recompiler and its tables (python, no game data: "They hold addresses, not game code")
# (only the top-level tools/android, the Android player's scripts, stays out: the recompiler's runtime folder has an android
# folder with headers the compiler needs)
foreach ($d in "tools", "config") {
    Copy-TrackedFiles @(Get-TrackedFiles "mh4n/$d" | Where-Object { $_ -notlike "mh4n/tools/android/*" }) $tools "mh4n/".Length
}

# 5. the instructions, the setup script and the source offer (and, in a test package, the helper files)
Copy-TrackedFiles (Get-TrackedFiles "windows/package") $pkg "windows/package/".Length
Remove-Item (Join-Path $pkg "1-PrepareGame.bat") -Force -ErrorAction SilentlyContinue  # the program asks for the files itself
Set-Content -Path (Join-Path $pkg "VERSION.txt") -Value ("Caravan4URecomp " + $Version) -Encoding ascii
# 5b. the launcher (Caravan4URecomp-Launcher.exe: edits the settings, starts the program and updates the package's files)
& powershell -NoProfile -ExecutionPolicy Bypass -File (Join-Path $source "launcher\build_launcher.ps1") -OutDir $pkg -Version $Version
if ($LASTEXITCODE -ne 0) { throw "build_launcher.ps1 failed" }
if ($Mode -eq "release") {
    foreach ($f in "2-GpuCheck.bat", "perf_summary.py", "LEEME-PRUEBA.txt") { Remove-Item (Join-Path $pkg $f) -Force -ErrorAction SilentlyContinue }
    # no settings file: whoever unzips a newer version over an older one keeps theirs (the program works without one)
    Remove-Item (Join-Path $pkg "Caravan4URecomp.ini") -Force -ErrorAction SilentlyContinue
} else {
    $ini = Join-Path $pkg "Caravan4URecomp.ini"
    $lines = Get-Content $ini | Where-Object { $_ -notmatch '^\s*(fps_counter|options)\s*=' }
    $lines += "fps_counter = on"
    $lines += 'options = --perf-log "%EXEDIR%\Caravan4URecomp-perf.csv"'
    $lines | Set-Content $ini -Encoding ascii
}

# 6. the complete corresponding source: the tree these binaries were built from, without version-control data and build output
$src = Join-Path $pkg "SOURCE"
New-Item -ItemType Directory -Force $src | Out-Null
$tmp = Join-Path $env:TEMP ("c4u-source-" + [guid]::NewGuid().ToString("N"))
Copy-TrackedFiles (Get-TrackedFiles ".") (Join-Path $tmp "Caravan4URecomp")
if ($PlumeD3D12Dir) {
    $plumeDst = Join-Path $tmp "deps\plume-d3d12"
    New-Item -ItemType Directory -Force $plumeDst | Out-Null
    foreach ($f in "plume_d3d12.h", "plume_d3d12.cpp", "D3D12MemAlloc.h", "D3D12MemAlloc.cpp", "LICENSE", "D3D12MA-LICENSE.txt", "d3d12ma.json") {
        $p = Join-Path $PlumeD3D12Dir $f
        if (Test-Path -LiteralPath $p -PathType Leaf) { Copy-Item -LiteralPath $p -Destination $plumeDst -Force }
    }
}
if ($FidelityFxSdkDir) {
    $ffxDst = Join-Path $tmp "deps\fidelityfx-1.1.4"
    New-Item -ItemType Directory -Force $ffxDst | Out-Null
    Copy-Item -LiteralPath (Join-Path $FidelityFxSdkDir "LICENSE.txt") -Destination $ffxDst -Force
    Copy-Item -LiteralPath (Join-Path $FidelityFxSdkDir "ffx-api") -Destination (Join-Path $ffxDst "ffx-api") -Recurse -Force
}
Compress-Archive -Path (Join-Path $tmp "*") -DestinationPath (Join-Path $src "Caravan4URecomp-source.zip") -Force
Remove-Item $tmp -Recurse -Force

# 7. nothing of the game: the checks that must never fail
$bad = @(Get-ChildItem $pkg -Recurse -File -Force | Where-Object { Test-GameFile $_.Name })
if ($bad) { Remove-Item $pkg -Recurse -Force; throw ("game files found in the package: " + ($bad.FullName -join ", ")) }
Add-Type -AssemblyName System.IO.Compression.FileSystem
$sourceZip = [IO.Compression.ZipFile]::OpenRead((Join-Path $src "Caravan4URecomp-source.zip"))
try { $zipBad = @($sourceZip.Entries | Where-Object { $_.Name -and (Test-GameFile $_.Name) } | ForEach-Object { $_.FullName }) }
finally { $sourceZip.Dispose() }
if ($zipBad) { Remove-Item $pkg -Recurse -Force; throw ("game files found in the source zip: " + ($zipBad -join ", ")) }

# 8. one zip to send
$zip = Join-Path $OutDir ($name + ".zip")
if (Test-Path $zip) { Remove-Item $zip -Force }
Compress-Archive -Path $pkg -DestinationPath $zip -CompressionLevel Optimal
# the SHA-256 of the zip, to publish beside it (the exe is not code-signed: users can check the download with this)
$hash = (Get-FileHash -Algorithm SHA256 $zip).Hash.ToLower()
Set-Content -Path ($zip + ".sha256") -Value ($hash + "  " + (Split-Path $zip -Leaf)) -Encoding ascii
Write-Host ("sha256: " + $hash)
Write-Host ("done: " + $zip + "  (" + [math]::Round((Get-Item $zip).Length / 1MB, 1) + " MB)")
