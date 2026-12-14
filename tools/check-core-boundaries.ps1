# Fails when src/core depends on Windows or UI headers.
$ErrorActionPreference = 'Stop'
$root = Split-Path $PSScriptRoot -Parent
$core = Join-Path $root 'src\core'
if (!(Test-Path $core)) { Write-Host 'core boundary: no src/core'; exit 0 }

$patterns = @(
    '#include\s*[<"]windows\.h[>"]',
    '#include\s*[<"]d2d1\.h[>"]',
    '#include\s*[<"]dwrite\.h[>"]',
    '#include\s*[<"]shlobj\.h[>"]',
    '#include\s*[<"]shellapi\.h[>"]',
    '#include\s*[<"]ole32\.h[>"]',
    '#include\s*[<"]common\.h[>"]',
    '\bHWND\b',
    '\bHDC\b',
    '\bID2D1[A-Za-z0-9_]*',
    '\bCreateFileW\b',
    '\bReg[A-Za-z0-9_]*\s*\('
)

$violations = @()
Get-ChildItem $core -Recurse -File -Include '*.h', '*.cpp' | ForEach-Object {
    $file = $_
    $text = [IO.File]::ReadAllText($file.FullName)
    foreach ($pattern in $patterns) {
        if ($text -match $pattern) {
            $violations += "$($file.FullName): $pattern"
        }
    }
}

if ($violations.Count -gt 0) {
    Write-Host 'Core boundary violations:' -ForegroundColor Red
    $violations | ForEach-Object { Write-Host "  $_" }
    exit 1
}
Write-Host 'core boundary: OK'
exit 0
