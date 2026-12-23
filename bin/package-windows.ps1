param (
    [string]$Executable = "build/Release/STACKS.exe",
    [string]$Output = "dist",
    # Optional: FEIG's 64-bit feusb.dll to include. It is FEIG's file, so it
    # is never committed; without it, copy it next to STACKS.exe yourself.
    [string]$FeusbDll = ""
)
$ErrorActionPreference = "Stop"
$root = Split-Path -Parent $PSScriptRoot
Set-Location $root
$version = (Select-String -Path CMakeLists.txt -Pattern 'project\(stacks VERSION ([0-9.]+)').Matches[0].Groups[1].Value
$outputPath = [IO.Path]::GetFullPath($Output)
$package = Join-Path $outputPath "STACKS"
if (Test-Path $package) { throw "Choose a fresh package output directory." }
New-Item -ItemType Directory -Path $package | Out-Null
$app = Join-Path $package "STACKS.exe"
Copy-Item $Executable $app
& windeployqt --release --no-compiler-runtime --qmldir "$root/src" $app
if ($LASTEXITCODE -ne 0) { throw "windeployqt failed." }

$qt = $env:QT_ROOT_DIR
if (-not $qt) { $qt = Split-Path -Parent (Split-Path -Parent (Get-Command windeployqt).Source) }
Copy-Item (Join-Path "$qt/bin" "Qt6Svg.dll") $package -Force
# Koha is reached over HTTPS, through Windows' own TLS (Schannel).
foreach ($plugin in @("imageformats/qsvg.dll", "iconengines/qsvgicon.dll", "tls/qschannelbackend.dll")) {
    $destination = Join-Path $package $plugin
    New-Item -Force -ItemType Directory (Split-Path -Parent $destination) | Out-Null
    Copy-Item (Join-Path "$qt/plugins" $plugin) $destination -Force
}

$vswhere = Join-Path ([Environment]::GetEnvironmentVariable("ProgramFiles(x86)")) "Microsoft Visual Studio/Installer/vswhere.exe"
$vs = & $vswhere -latest -products '*' -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
if (-not $vs) { throw "Visual Studio C++ build tools are needed for the x64 runtime." }
$versions = Get-ChildItem (Join-Path $vs "VC/Redist/MSVC") -Directory | Where-Object {
    $_.Name -match '^\d+\.\d+\.\d+$' -and (Test-Path (Join-Path $_.FullName "x64/Microsoft.VC143.CRT"))
}
$runtime = $versions | Sort-Object { [version]$_.Name } -Descending | Select-Object -First 1
if (-not $runtime) { throw "The Visual Studio x64 application-local runtime is missing." }
Copy-Item (Join-Path $runtime.FullName "x64/Microsoft.VC143.CRT/*.dll") $package

function Test-X64([string]$path) {
    $reader = [IO.BinaryReader]::new([IO.File]::OpenRead($path))
    try {
        $reader.BaseStream.Position = 0x3c
        $reader.BaseStream.Position = $reader.ReadInt32()
        return $reader.ReadUInt32() -eq 0x00004550 -and $reader.ReadUInt16() -eq 0x8664
    } finally { $reader.Dispose() }
}
if (-not (Test-X64 $app)) { throw "STACKS.exe is not a Windows x64 executable." }
if ($FeusbDll) {
    if (-not (Test-X64 $FeusbDll)) { throw "$FeusbDll is not the 64-bit feusb.dll." }
    Copy-Item $FeusbDll (Join-Path $package "feusb.dll")
}

foreach ($file in @("Qt6Core.dll", "Qt6Quick.dll", "Qt6Svg.dll", "Qt6Network.dll", "platforms/qwindows.dll", "imageformats/qsvg.dll", "tls/qschannelbackend.dll",
                    "msvcp140.dll", "qml/QtQuick/Controls/qmldir", "qml/QtQuick/Dialogs/qmldir",
                    "Qt6WebEngineCore.dll", "QtWebEngineProcess.exe", "resources/icudtl.dat", "resources/qtwebengine_resources.pak",
                    "qml/QtWebEngine/qmldir")) {
    if (-not (Test-Path (Join-Path $package $file))) { throw "The package is missing $file." }
}

Copy-Item LICENSE (Join-Path $package "LICENSE-STACKS.txt")
foreach ($license in @("LGPL-3.0-only.txt", "GPL-3.0-only.txt")) {
    Invoke-WebRequest "https://raw.githubusercontent.com/qt/qtbase/v6.8.3/LICENSES/$license" -OutFile (Join-Path $package $license)
}
"@echo off`r`nstart `"`" `"%~dp0STACKS.exe`" --demo`r`n" | Set-Content (Join-Path $package "STACKS demo (no reader or Koha).cmd") -Encoding ascii -NoNewline
@"
STACKS (Staff Toolkit for Automated Circulation, Koha and Self Check Out) $version for Windows x64

UNOFFICIAL AND EXPERIMENTAL. STACKS is an independent project. It isn't part
of the Koha project, and isn't affiliated with, endorsed by or supported by
the Koha community, ByWater Solutions, FEIG or MK Solutions; their names
appear only to say what STACKS works with. It comes with no warranty: try it
with test items and a test Koha before relying on it.

Library RFID tools for FEIG HF readers, working with Koha, spine label
printing and a self-checkout kiosk. USB readers (ID MR103, ID ISC.MR102 and similar) or network readers
such as the ID ISC.PRH200 wand.

- Staff Circ makes the reader the RFID pad of Koha's staff interface, through
  ByWater Solutions' Koha RFID plugin (koha-plugin-rfid).
- Tag Writer writes barcodes to new tags.
- Retagger rewrites older library tags (ITG 16, Tech Logic, 3M, Danish and
  others) as ISO 28560-2.
- Spine Labels prints spine labels from Koha with each branch's templates.
  It needs no reader.
- Inspector shows everything on a tag without changing it.
- Inventory pulls a shelf list from Koha once, then checks every scan against
  it: what's missing, problem items (withdrawn, lost, checked out...), and
  items that aren't in the report. Each list exports to CSV.
- Shelf Order finds items out of call number order.
- Self Check turns the computer and its reader into a self-checkout kiosk for
  patrons, through Koha's SIP2 server, with printed or emailed receipts, the
  library's events and a screensaver. Kiosk Stats reports what it did.

Help (F1) has step-by-step setup pages for USB readers and feusb.dll, PRH200
wands and Koha, and a page for each module with its settings.

If Windows blocks STACKS
STACKS isn't code-signed yet, so Windows 11's Smart App Control may block
STACKS.exe. Smart App Control can't allow a single program: turn it off in
Windows Security > App & browser control > Smart App Control settings.
Up-to-date Windows 11 can turn it back on there later; older versions can't
without reinstalling Windows. On a computer your IT department manages, ask
them.

Reader setup
1. Download "FEIG ID USB Driver for Windows 10/11" (v3.26 or later) from the
   HF Readers / UHF Readers section of FEIG's drivers page:
   https://www.feig.de/en/drivers/
   or directly:
   https://www.feig.de/wp-content/uploads/setup_feigidusb_v3.26.0_win10_build2020120901.zip
   Unzip it and run the setup_feigidusb installer in it.
2. From the same unzipped folder, copy the 64-bit DLL,
   feusb.dll\feusb.dll x64\feusb.dll (v6 or later), into this folder, next to
   STACKS.exe. STACKS also finds it on PATH.
3. Close other programs that use the reader (returns machine software,
   ISOStart), then open STACKS.exe.

For a PRH200 wand: put it in ISO Host Mode with ISOStart, then choose
FEIG network reader in Reader settings and enter its IP address and port
(usually 10001). FEIG's driver and feusb.dll are only needed for USB readers.

Koha setup (Inventory, Shelf Order, Spine Labels, Tag Writer's lookup)
Enter the staff interface's address in Koha settings (it must be https://),
then sign in with your own Koha username and password. The account needs the
catalogue permission. STACKS never saves the password. If a firewall such as
Cloudflare stops that sign-in, STACKS shows Koha's own login page instead.
Apart from Inventory's optional Last seen updates, STACKS only reads from
Koha.

Koha setup (Staff Circ)
Install the Koha RFID plugin in Koha (Administration > Plugins). Open Staff
Circ in STACKS, then open Check out or Check in in Koha and allow the site when
STACKS asks. STACKS answers on this computer only, on port 4039.

Koha setup (Self Check)
Add a SIP2 account for the kiosk to Koha's SIP2 configuration, for a patron
with the circulate permission. Enter it in Self Check Settings > SIP2, set
the staff PIN on the Kiosk page, then Start Kiosk Mode. Staff leave the kiosk
with Ctrl+Alt+F2 and the staff PIN. To stop the Windows key's shortcuts
(Windows+L too), Ctrl+Alt+Delete's Lock, Switch user, Sign out, Change
password and Task Manager, and touchscreen swipes from the edges and with
three or four fingers, use Turn them off on the Kiosk page (Windows asks for
administrator permission); Restore them brings them back. Switch user and
edge swipes go for every Windows user of the computer; the rest for the
Windows user STACKS runs as. Some only take effect after signing out and
back in, or restarting.

Keep the DLLs and subfolders with the executable; the folder can live
anywhere, including a USB drive. Settings, logs, the inventory in progress,
spine label templates and any custom theme are stored for the current user in
%LOCALAPPDATA%\STACKS. The SIP and mail server passwords are kept in Windows Credential Manager for that Windows user, never
in that folder.
The first time STACKS opens, it copies the settings, logs and inventories from
its old names, GIFT and Tag Magic, or from Wanddex 0.3 or Retagger 0.2.

To look around without a reader or Koha, open
"STACKS demo (no reader or Koha).cmd".

STACKS is licensed under GPLv3 (LICENSE-STACKS.txt).
Qt 6.8.3 is dynamically linked under LGPL v3.
Corresponding Qt source, including Qt Base, Declarative, SVG and
WebEngine (which contains Chromium):
https://download.qt.io/archive/qt/6.8/6.8.3/submodules/
You can replace the Qt libraries with compatible builds. See the included
license texts for terms.
"@ | Set-Content (Join-Path $package "Read me.txt") -Encoding utf8

# Run the deployed application without a development Qt on PATH.
$smoke = Join-Path $outputPath "smoke.png"
$offscreen = Join-Path $package "platforms/qoffscreen.dll"
$temporaryPlugin = -not (Test-Path $offscreen)
if ($temporaryPlugin) { Copy-Item (Join-Path "$qt/plugins" "platforms/qoffscreen.dll") $offscreen }
$savedPath = $env:PATH
try {
    $env:PATH = "$env:SystemRoot/System32;$env:SystemRoot"
    Remove-Item Env:QT_PLUGIN_PATH, Env:QML2_IMPORT_PATH, Env:QML_IMPORT_PATH -ErrorAction SilentlyContinue
    $env:QT_QPA_PLATFORM = "offscreen"
    $env:QT_QUICK_BACKEND = "software"
    $env:STACKS_SCREENSHOT = $smoke
    $env:STACKS_SCREENSHOT_KEYS = "Alt+1 Ctrl+1"
    $process = Start-Process -FilePath $app -ArgumentList "--demo" -WorkingDirectory $package -PassThru
    if (-not $process.WaitForExit(30000)) {
        $process.Kill()
        throw "The portable app did not exit after the startup check."
    }
    if ($process.ExitCode -ne 0 -or -not (Test-Path $smoke)) {
        throw "The portable app failed its standalone startup check."
    }
} finally {
    $env:PATH = $savedPath
    if ($temporaryPlugin) { Remove-Item $offscreen }
}

# Nothing local or FEIG's own (unless asked for) goes into the package.
$unexpected = Get-ChildItem $package -Recurse -File | Where-Object {
    $_.Name -match '^(settings\.json|retag-log\.csv|reader-communication\.log|report(-previous)?\.json|scans(-previous)?\.csv|last-scope\.json|NOTES\.md)$' -or $_.Extension -match '^\.(pdb|pem|key)$'
}
if ($unexpected) { throw "Unexpected local data in the portable package." }
if (-not $FeusbDll -and (Test-Path (Join-Path $package "feusb.dll"))) { throw "feusb.dll was not requested." }
$archive = Join-Path $outputPath "STACKS-$version-Windows-x64.zip"
Compress-Archive -Path $package -DestinationPath $archive
Get-FileHash -Algorithm SHA256 $archive
