# Builds and runs portable core tests (text codec, edit session, tutorial JSON).
$ErrorActionPreference = 'Stop'
$root = Split-Path (Split-Path $PSScriptRoot -Parent) -Parent
$gxx = Join-Path $root 'tools\w64devkit\bin\g++.exe'
if (!(Test-Path $gxx)) {
    $cmd = Get-Command g++ -ErrorAction SilentlyContinue
    if (!$cmd) { throw 'g++ not found' }
    $gxx = $cmd.Source
}
$build = Join-Path $root 'build'
New-Item -ItemType Directory -Force $build | Out-Null
$exe = Join-Path $build 'test_core.exe'
& $gxx -std=c++20 -finput-charset=UTF-8 "-I$(Join-Path $root 'src')" -O2 `
    (Join-Path $root 'tools\tests\test_core.cpp') `
    (Join-Path $root 'src\core\text_codec.cpp') `
    (Join-Path $root 'src\core\edit_session.cpp') `
    (Join-Path $root 'src\core\tutorial_model.cpp') `
    (Join-Path $root 'src\core\text_search.cpp') `
    (Join-Path $root 'src\json.cpp') `
    -o $exe
if ($LASTEXITCODE -ne 0) { throw 'core test build failed' }
& $exe
exit $LASTEXITCODE
