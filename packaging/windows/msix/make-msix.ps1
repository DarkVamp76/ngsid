# ngSid MSIX for the Microsoft Store (unsigned: the Store signs it).
# Usage (Windows, Windows SDK installed):  pwsh packaging/windows/msix/make-msix.ps1 -Version 0.10.0 -SrcDir <unpacked ZIP>\ngSid -Out dist\ngSid-windows-x64.msix
param(
  [Parameter(Mandatory)][string]$Version,
  [Parameter(Mandatory)][string]$SrcDir,
  [Parameter(Mandatory)][string]$Out
)
$ErrorActionPreference = 'Stop'
$here = $PSScriptRoot

# x.y.z -> x.y.z.0 (the Store requires the fourth part to be 0)
$v = ($Version -replace '^v', '') -replace '-.*$', ''
$parts = @($v.Split('.') | Where-Object { $_ -match '^\d+$' })
if ($parts.Count -lt 1) { $parts = @('0') }
while ($parts.Count -lt 3) { $parts += '0' }
$v4 = ($parts[0..2] -join '.') + '.0'

$stage = Join-Path ([IO.Path]::GetTempPath()) ("ngsid-msix-" + [guid]::NewGuid())
New-Item -ItemType Directory -Path $stage | Out-Null
Copy-Item (Join-Path $SrcDir '*') $stage -Recurse
Copy-Item (Join-Path $here 'Assets') $stage -Recurse
(Get-Content (Join-Path $here 'AppxManifest.xml.in') -Raw).Replace('@VERSION@', $v4) |
  Set-Content -Path (Join-Path $stage 'AppxManifest.xml') -Encoding utf8

$makeappx = Get-ChildItem "${env:ProgramFiles(x86)}\Windows Kits\10\bin\*\x64\makeappx.exe" |
  Sort-Object FullName -Descending | Select-Object -First 1
if (-not $makeappx) { throw 'makeappx.exe not found (Windows SDK)' }
New-Item -ItemType Directory -Force -Path (Split-Path -Parent $Out) | Out-Null
& $makeappx.FullName pack /o /d $stage /p $Out
if ($LASTEXITCODE -ne 0) { throw "makeappx failed ($LASTEXITCODE)" }
Remove-Item $stage -Recurse -Force
Write-Host "$Out (version $v4)"
