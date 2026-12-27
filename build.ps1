# Builds R6 STUDIO (Release), runs the tests and packages it.
#
#   powershell -ExecutionPolicy Bypass -File build.ps1             # build + test
#   powershell -ExecutionPolicy Bypass -File build.ps1 -Deploy     # + portable folder in dist\R6 STUDIO
#   powershell -ExecutionPolicy Bypass -File build.ps1 -Release    # + release\ (single-file EXE, portable folder, zip)
#   ... -Release -Sign                                           # + release\update\ (signed manifest + file to upload;
#                                                                  #   needs the release key: tools\r6sign keygen)
#
# Requires Qt 6 (MinGW) - defaults to C:\Qt\6.8.3\mingw_64 with Qt's MinGW 13.1 toolchain.
param(
    [switch]$Deploy,
    [switch]$Release,
    [switch]$SkipTests,
    [switch]$Sign,
    [string]$UpdateBaseUrl = '',  # empty = <updateUrl from release.json>/v1/desktop/files
    [string]$NotesFile = '',      # what the update says about itself in the app (empty = release-notes.txt)
    [string]$HistoryFile = '',    # JSON array of the earlier releases people can go back to (see tools\r6sign)
    [string]$QtDir = 'C:\Qt\6.8.3\mingw_64',
    [string]$MinGW = 'C:\Qt\Tools\mingw1310_64\bin'
)
$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent $MyInvocation.MyCommand.Path
$build = Join-Path $root 'build'
$env:PATH = "$MinGW;$QtDir\bin;$env:PATH"
if ($Release) { $Deploy = $true }
# The update server and the public signing keys built into the app (docs\TECHNICAL.md, Updates).
$config = Get-Content -Raw (Join-Path $root 'release.json') | ConvertFrom-Json

# CMake 4 reads the backslashes in these paths as escapes.
$qtPath = $QtDir.Replace('\', '/')
$gccPath = $MinGW.Replace('\', '/')
cmake -S $root -B $build -G Ninja -DCMAKE_BUILD_TYPE=Release "-DCMAKE_PREFIX_PATH=$qtPath" `
    "-DCMAKE_CXX_COMPILER=$gccPath/g++.exe" "-DCMAKE_RC_COMPILER=$gccPath/windres.exe" `
    "-DR6_UPDATE_URL=$($config.updateUrl)" "-DR6_UPDATE_PUBLIC_KEYS=$($config.updateKeys)"
if ($LASTEXITCODE) { throw 'CMake configure failed' }
cmake --build $build --parallel
if ($LASTEXITCODE) { throw 'Build failed' }

if (-not $SkipTests) {
    & (Join-Path $build 'r6studio_tests.exe') -o "$build\test-results.txt,txt"
    $code = $LASTEXITCODE
    Get-Content "$build\test-results.txt" | Select-Object -Last 3
    if ($code) { throw "Tests failed ($code)" }
    & (Join-Path $build 'r6online_tests.exe') -o "$build\online-test-results.txt,txt"
    $code = $LASTEXITCODE
    Get-Content "$build\online-test-results.txt" | Select-Object -Last 2
    if ($code) { throw "Online tests failed ($code)" }
}

$dist = Join-Path $root 'dist\R6 STUDIO'
if ($Deploy) {
    # Only what is in the source's data folder may ship, not what an earlier build left behind.
    $extra = @(Get-ChildItem -Recurse -File (Join-Path $build 'data') | Where-Object {
        -not (Test-Path (Join-Path $root ('data' + $_.FullName.Substring((Join-Path $build 'data').Length)))) })
    if ($extra) { throw "Not in data\, but would ship: $($extra.FullName -join ', ')" }
    if (Test-Path $dist) { Remove-Item -Recurse -Force $dist }
    New-Item -ItemType Directory -Force $dist | Out-Null
    Copy-Item (Join-Path $build 'R6Studio.exe') $dist
    Copy-Item -Recurse (Join-Path $build 'data') $dist
    & "$QtDir\bin\windeployqt.exe" --release --no-translations --no-system-d3d-compiler --no-opengl-sw `
        --skip-plugin-types qmltooling,generic,networkinformation,iconengines `
        (Join-Path $dist 'R6Studio.exe') | Out-Null
    if ($LASTEXITCODE) { throw 'windeployqt failed' }
    # HTTPS for the optional online features: keep only Qt's Schannel backend (Windows' own TLS and
    # certificate store). No OpenSSL is shipped.
    foreach ($tls in 'qopensslbackend.dll', 'qcertonlybackend.dll') { Remove-Item (Join-Path $dist "tls\$tls") -ErrorAction SilentlyContinue }
    if (-not (Test-Path (Join-Path $dist 'tls\qschannelbackend.dll'))) { throw 'Schannel TLS plugin missing' }
    # MinGW runtime
    foreach ($dll in 'libgcc_s_seh-1.dll', 'libstdc++-6.dll', 'libwinpthread-1.dll') {
        Copy-Item (Join-Path $MinGW $dll) $dist -Force
    }
    Write-Output "Portable build ready: $dist"
}

if ($Release) {
    $m = Select-String -Path (Join-Path $root 'CMakeLists.txt') -Pattern '^\s+VERSION (\d+)\.(\d+)\.(\d+)' | Select-Object -First 1
    $ver = $m.Matches[0].Groups
    $version = "$($ver[1]).$($ver[2]).$($ver[3])"  # internal; people see $shown
    $shown = (Select-String -Path (Join-Path $root 'CMakeLists.txt') -Pattern '^set\(R6_SHOWN_VERSION "([0-9.]+)"\)').Matches[0].Groups[1].Value
    $sv = ($shown + '.0.0.0').Split('.')

    # 1. Pack the portable folder into the launcher payload.
    $lb = Join-Path $build 'launcher'
    New-Item -ItemType Directory -Force $lb | Out-Null
    & "$MinGW\g++.exe" -O2 -std=c++20 -municode -static (Join-Path $root 'launcher\packer.cpp') -o (Join-Path $lb 'r6packer.exe') -lcabinet
    if ($LASTEXITCODE) { throw 'Packer build failed' }
    & (Join-Path $lb 'r6packer.exe') $dist (Join-Path $lb 'payload.bin')
    if ($LASTEXITCODE) { throw 'Packing failed' }

    # 2. Resources (windres cannot handle spaces in paths: compile from inside the folder).
    Copy-Item (Join-Path $root 'launcher\launcher.rc'), (Join-Path $root 'launcher\launcher.manifest'), (Join-Path $root 'resources\app.ico') $lb -Force
    @(
        "#define R6_VER_MAJOR $($sv[0])",
        "#define R6_VER_MINOR $($sv[1])",
        "#define R6_VER_PATCH $($sv[2])",
        "#define R6_VER_STRING `"$shown`""
    ) | Set-Content -Encoding ascii (Join-Path $lb 'version.h')
    Push-Location $lb
    try {
        & "$MinGW\windres.exe" -O coff -i launcher.rc -o launcher_res.o
        if ($LASTEXITCODE) { throw 'Launcher resources failed' }
    } finally { Pop-Location }

    # 3. Static, GUI-subsystem launcher: no DLLs besides Windows itself.
    $single = Join-Path $lb 'R6 STUDIO.exe'
    & "$MinGW\g++.exe" -O2 -std=c++20 -municode -mwindows -static -s (Join-Path $root 'launcher\launcher.cpp') (Join-Path $lb 'launcher_res.o') -o $single -lcabinet
    if ($LASTEXITCODE) { throw 'Launcher build failed' }

    # Release-signing tool (key stays in Windows key storage; see tools\r6sign\r6sign.cpp).
    New-Item -ItemType Directory -Force (Join-Path $build 'tools') | Out-Null
    $r6sign = Join-Path $build 'tools\r6sign.exe'
    & "$MinGW\g++.exe" -O2 -std=c++20 -municode -static (Join-Path $root 'tools\r6sign\r6sign.cpp') -o $r6sign -lncrypt -lbcrypt -lcrypt32
    if ($LASTEXITCODE) { throw 'r6sign build failed' }

    # 4. Release folder: single EXE, portable folder, zip of the portable folder.
    $rel = Join-Path $root 'release'
    if (Test-Path $rel) { Remove-Item -Recurse -Force $rel }
    New-Item -ItemType Directory -Force $rel | Out-Null
    Copy-Item $single $rel
    $portable = Join-Path $rel 'R6 STUDIO (portable folder)'
    Copy-Item -Recurse $dist $portable
    Compress-Archive -Path $portable -DestinationPath (Join-Path $rel "R6 STUDIO $shown portable.zip") -CompressionLevel Optimal
    Copy-Item (Join-Path $root 'release-notes.txt') (Join-Path $rel 'READ ME.txt') -ErrorAction SilentlyContinue
    if ($Sign) {
        if (-not $UpdateBaseUrl) { $UpdateBaseUrl = $config.updateUrl.TrimEnd('/') + '/v1/desktop/files' }
        if (-not $NotesFile) { $NotesFile = Join-Path $root 'release-notes.txt' }
        # One name per version: Cloudflare keeps copies of .exe files, so a reused name would hand out the old program.
        $exeName = "R6-STUDIO-$version.exe"
        $upd = Join-Path $rel 'update'
        New-Item -ItemType Directory -Force (Join-Path $upd 'files') | Out-Null
        Copy-Item (Join-Path $rel 'R6 STUDIO.exe') (Join-Path $upd "files\$exeName")
        $extra = @('--shown', $shown)
        if ($HistoryFile) { $extra += @('--history', $HistoryFile) }
        & $r6sign release @extra --name $config.signingKeyName --days 730 --version $version --file (Join-Path $upd "files\$exeName") --url ($UpdateBaseUrl.TrimEnd('/') + "/$exeName") `
            --notes $NotesFile --out (Join-Path $upd 'stable.r6update')
        if ($LASTEXITCODE) { throw 'Signing failed' }
        Write-Output "Signed update ready to upload: $upd (contents go to <STORAGE_DIR>/updates on the server)"
    }
    Write-Output "Release $version (shown as $shown) ready: $rel"
    Get-ChildItem $rel | Select-Object Name, @{ n = 'MB'; e = { if ($_.PSIsContainer) { [math]::Round(((Get-ChildItem $_.FullName -Recurse -File | Measure-Object Length -Sum).Sum) / 1MB, 1) } else { [math]::Round($_.Length / 1MB, 1) } } }
}
