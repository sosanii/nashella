[CmdletBinding()]
param(
  [string]$Configuration = 'Release',
  [switch]$Build
)
$ErrorActionPreference = 'Stop'
$root = Split-Path $PSScriptRoot -Parent
$exe = Join-Path $root "build\windows-msvc\$Configuration\NashellaShell.exe"
$windeploy = 'C:\Qt\6.8.3\msvc2022_64\bin\windeployqt.exe'

if ($Build -or !(Test-Path $exe)) {
  $env:CMAKE_PREFIX_PATH = 'C:\Qt\6.8.3\msvc2022_64'
  $env:PATH = "C:\Qt\6.8.3\msvc2022_64\bin;$env:PATH"
  if (!(Test-Path 'C:\Qt\6.8.3\msvc2022_64\bin\qmake.exe')) {
    & (Join-Path $PSScriptRoot 'Install-Qt683.ps1')
  }
  & cmake --preset windows-msvc
  if ($LASTEXITCODE -ne 0) { throw "cmake configure failed ($LASTEXITCODE)" }
  & cmake --build --preset release
  if ($LASTEXITCODE -ne 0) { throw "build failed ($LASTEXITCODE)" }
}

if (!(Test-Path $exe)) { throw "Exe not found: $exe" }

# Smart runtime dependency check: deploy Qt/QML runtime beside exe when missing.
$needsDeploy = !(Test-Path (Join-Path (Split-Path $exe) 'platforms\qwindows.dll')) -or !(Test-Path (Join-Path (Split-Path $exe) 'Qt6Core.dll')) -or !(Test-Path (Join-Path (Split-Path $exe) 'qml\QtQuick'))
if ($needsDeploy) {
  if (!(Test-Path $windeploy)) { throw "windeployqt not found: $windeploy. Run scripts/Install-Qt683.ps1 first." }
  Write-Output 'Deploying Qt runtime dependencies...'
  & $windeploy --release --no-translations --qmldir (Join-Path $root 'src\presentation') $exe
  if ($LASTEXITCODE -ne 0) { throw "windeployqt failed ($LASTEXITCODE)" }
}

Write-Output "Starting: $exe"
Start-Process -FilePath $exe
