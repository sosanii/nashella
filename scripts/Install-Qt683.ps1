param(
  [string]$QtRoot = 'C:\Qt',
  [string]$Version = '6.8.3',
  [string]$Arch = 'msvc2022_64'
)
$ErrorActionPreference = 'Stop'
$target = Join-Path $QtRoot "$Version\$Arch"
$qmake = Join-Path $target 'bin\qmake.exe'
if (Test-Path $qmake) { Write-Output "Qt already installed: $target"; exit 0 }

$base = 'https://ftp.acc.umu.se/mirror/qt.io/qtproject/online/qtsdkrepository/windows_x86/desktop/qt6_683/qt6_683'
$ver = '6.8.3-0-202503201308'
$items = @(
  @{pkg='qt.qt6.683.win64_msvc2022_64'; f='qtbase-Windows-Windows_11_23H2-MSVC2022-Windows-Windows_11_23H2-X86_64.7z'},
  @{pkg='qt.qt6.683.win64_msvc2022_64'; f='qtsvg-Windows-Windows_11_23H2-MSVC2022-Windows-Windows_11_23H2-X86_64.7z'},
  @{pkg='qt.qt6.683.win64_msvc2022_64'; f='qtdeclarative-Windows-Windows_11_23H2-MSVC2022-Windows-Windows_11_23H2-X86_64.7z'},
  @{pkg='qt.qt6.683.win64_msvc2022_64'; f='qttools-Windows-Windows_11_23H2-MSVC2022-Windows-Windows_11_23H2-X86_64.7z'},
  @{pkg='qt.qt6.683.win64_msvc2022_64'; f='qttranslations-Windows-Windows_11_23H2-MSVC2022-Windows-Windows_11_23H2-X86_64.7z'},
  @{pkg='qt.qt6.683.win64_msvc2022_64'; f='d3dcompiler_47-x64.7z'},
  @{pkg='qt.qt6.683.win64_msvc2022_64'; f='opengl32sw-64-mesa_11_2_2-signed_sha256.7z'},
  @{pkg='qt.qt6.683.addons.qt5compat.win64_msvc2022_64'; f='qt5compat-Windows-Windows_11_23H2-MSVC2022-Windows-Windows_11_23H2-X86_64.7z'},
  @{pkg='qt.qt6.683.addons.qtshadertools.win64_msvc2022_64'; f='qtshadertools-Windows-Windows_11_23H2-MSVC2022-Windows-Windows_11_23H2-X86_64.7z'}
)
$tmp = Join-Path $env:TEMP 'nashella-qt683'
New-Item -ItemType Directory -Force -Path $tmp,$QtRoot | Out-Null
$py = Get-Command python -ErrorAction SilentlyContinue | Where-Object Source -notmatch 'WindowsApps' | Select-Object -First 1 -ExpandProperty Source
if (-not $py) { $py = 'C:\Users\s0san\AppData\Local\Programs\Python\Python312\python.exe' }
if (-not (Test-Path $py)) { throw 'Python not found. Install Python 3.12 first.' }

# Ensure py7zr
& $py -m pip show py7zr *> $null
if ($LASTEXITCODE -ne 0) { & $py -m pip install --user py7zr | Out-Null }

$i = 0
foreach($it in $items){
  $i++
  $url = "$base/$($it.pkg)/$ver$($it.f)"
  $dest = Join-Path $tmp $it.f
  if (!(Test-Path $dest) -or (Get-Item $dest).Length -lt 1000) {
    Write-Output "Downloading ($i/$($items.Count)) $($it.f)"
    Invoke-WebRequest -Uri $url -OutFile $dest -UseBasicParsing
  } else {
    Write-Output "Already downloaded ($i/$($items.Count)) $($it.f)"
  }
}

$extract = @"
import os, py7zr
tmp=r'$($tmp.Replace("'","''"))'
out=r'$($QtRoot.Replace("'","''"))'
files = [$(($items | ForEach-Object { "'$($_.f)'" }) -join ',')]
for i,f in enumerate(files,1):
    print(f'Extracting {i}/{len(files)} {f}', flush=True)
    with py7zr.SevenZipFile(os.path.join(tmp,f),'r') as z:
        z.extractall(out)
print('DONE')
"@
$extractPath = Join-Path $tmp 'extract.py'
Set-Content -LiteralPath $extractPath -Value $extract -Encoding utf8
& $py $extractPath

# Normalize layout if archives extracted to QtRoot root
if (!(Test-Path $qmake) -and (Test-Path (Join-Path $QtRoot 'bin\qmake.exe'))) {
  New-Item -ItemType Directory -Force -Path $target | Out-Null
  foreach($name in 'bin','doc','include','lib','metatypes','mkspecs','modules','phrasebooks','plugins','qml','sbom','translations'){
    $p = Join-Path $QtRoot $name
    if (Test-Path $p) { Move-Item -LiteralPath $p -Destination $target -Force }
  }
  foreach($name in 'd3dcompiler_47.dll','opengl32sw.dll'){
    $p = Join-Path $QtRoot $name
    if (Test-Path $p) { Move-Item -LiteralPath $p -Destination $target -Force }
  }
}

if (!(Test-Path $qmake)) { throw "Qt install finished but qmake not found at $qmake" }
Write-Output "Qt installed: $target"
