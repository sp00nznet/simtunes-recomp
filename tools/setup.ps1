# One-click setup for the SimTunes static recompilation. Run it by
# double-clicking Setup.cmd in the repo folder; the README's "Build" section is
# the same thing by hand.
#
# It checks the tools, copies the SIMTUNES folder of your own disc to game\
# (the game saves its tunes there), catalogs SIMTUNES.EXE, lifts it to C,
# builds build\simtunes.exe and leaves a shortcut. Each step is skipped when
# its output already exists (-Force redoes them). Everything goes to setup.log.
#
#   -Disc <E:\, image or folder>   your disc: a drive, its .cue or .iso, or a folder
#                             with one of those or the disc's files in it
#   -Yes                      answer yes to every install question
#
# The toolkit is ..\pcrecomp (PCRECOMP overrides it).
param([switch]$Force, [switch]$Yes, [string]$Disc = "")

$ErrorActionPreference = 'Stop'
$Root = Split-Path -Parent $PSScriptRoot
$Toolkit = $env:PCRECOMP
if (-not $Toolkit) {
  $Toolkit = Join-Path (Split-Path -Parent $Root) 'pcrecomp'
}
$env:PCRECOMP = $Toolkit   # the Python steps read it too
$Log = Join-Path $Root 'setup.log'
Set-Location $Root
function Log($t) { Add-Content -Path $Log -Value $t -Encoding UTF8 }
Log "==== setup $(Get-Date -Format s)"

function Say($t, $c = 'Gray') { Write-Host $t -ForegroundColor $c; Log $t }
function Step($n, $t) { Write-Host ""; Say "[$n/6] $t" 'Cyan' }
function Pause-End { if (-not $Yes -and $env:RECOMP_LAUNCHER -ne '1') { Read-Host "Press Enter to close" | Out-Null } }
function Fail($t) {
  Say ""; Say "Setup stopped: $t" 'Red'
  Say "The details are in $Log. Fix that and run Setup.cmd again; finished steps are skipped." 'Yellow'
  Pause-End; exit 1
}
trap { Fail "$_" }
function Ask($q) { if ($Yes) { Say "$q yes"; return $true }; $a = Read-Host "$q [Y/n]"; return -not ($a -match '^[nN]') }
function Refresh-Path {
  $env:Path = [Environment]::GetEnvironmentVariable('Path', 'Machine') + ';' + [Environment]::GetEnvironmentVariable('Path', 'User')
}
# Run a program with its output in the log. Windows PowerShell turns a native
# program's stderr into errors, so 'Stop' is off while it runs.
function Exec([string[]]$cmd) {
  $old = $ErrorActionPreference; $ErrorActionPreference = 'Continue'
  $rest = @($cmd | Select-Object -Skip 1)   # @(): a one-element slice would splat as characters
  & $cmd[0] @rest 2>&1 | ForEach-Object { Log "$_" }
  $code = $LASTEXITCODE
  $ErrorActionPreference = $old
  return $code
}
function Run($what, [string[]]$cmd) {
  Say "  $what..."
  $code = Exec $cmd
  if ($code -ne 0) { Fail "$what failed (exit code $code)." }
}

if ($env:RECOMP_LAUNCHER -ne '1') { Clear-Host }
Say "SimTunes: static recompilation setup" 'White'
Say "You need your own SimTunes disc (the CD, a mounted ISO or its files), and about 1 GB free."

# ---------------------------------------------------------------- tools
Step 1 "Checking the tools"
# A Python that answers "Python 3.x". The Store's placeholder "python" (the
# one that opens the Store) answers nothing, so asking is the reliable test.
function Find-Python {
  # The per-user install winget makes, before PATH has it.
  $user = @(Get-ChildItem "$env:LOCALAPPDATA\Programs\Python\Python3*\python.exe" -ErrorAction SilentlyContinue | Sort-Object FullName -Descending | ForEach-Object { ,@($_.FullName) })
  foreach ($c in (@(@('py', '-3'), @('python'), @('python3')) + $user)) {
    if (-not (Get-Command $c[0] -ErrorAction SilentlyContinue)) { continue }
    $old = $ErrorActionPreference; $ErrorActionPreference = 'Continue'
    $rest = @($c | Select-Object -Skip 1)
    $v = (& $c[0] @rest --version 2>&1 | Out-String).Trim()
    $ErrorActionPreference = $old
    if ($v -match '^Python 3\.(\d+)' -and [int]$Matches[1] -ge 10) { return ,$c }
  }
  return $null
}
$pyargs = Find-Python
if (-not $pyargs) {
  Say "  Python 3.10 or newer is not installed."
  if (-not (Ask "  Install Python 3.12 now (winget, for your user only, about 30 MB)?")) { Fail "Python 3 is required." }
  if (-not (Get-Command winget -ErrorAction SilentlyContinue)) {
    Fail "winget is missing. Install 'App Installer' from the Microsoft Store, or install Python yourself."
  }
  Exec @('winget', 'install', '-e', '--id', 'Python.Python.3.12', '--scope', 'user', '--accept-package-agreements', '--accept-source-agreements') | Out-Null
  Refresh-Path
  $pyargs = Find-Python
  if (-not $pyargs) { Fail "Python installed, but it can't be found. Install Python 3.12 from python.org yourself." }
}
Say "  Python: $($pyargs -join ' ')"

if ((Exec ($pyargs + @('-c', 'import pefile, capstone'))) -ne 0) {
  Say "  The Python packages pefile and capstone are missing (about 30 MB)."
  if (-not (Ask "  Install them now (pip, for your user only)?")) { Fail "pefile and capstone are required." }
  Run "Installing pefile and capstone" ($pyargs + @('-m', 'pip', 'install', '--user', 'pefile', 'capstone'))
}

if (-not (Test-Path (Join-Path $Toolkit 'tools\lift\lift32.py'))) {
  Say "  The pcrecomp toolkit is not beside this folder ($Toolkit)."
  if (-not (Get-Command git -ErrorAction SilentlyContinue)) {
    if (-not (Ask "  git is needed to fetch it. Install Git for Windows now (winget, about 60 MB)?")) { Fail "git is needed to fetch pcrecomp." }
    if (-not (Get-Command winget -ErrorAction SilentlyContinue)) { Fail "winget is missing. Install Git for Windows yourself." }
    Exec @('winget', 'install', '-e', '--id', 'Git.Git', '--accept-package-agreements', '--accept-source-agreements') | Out-Null
    Refresh-Path
    if (-not (Get-Command git -ErrorAction SilentlyContinue)) { Fail "Git did not install. Install Git for Windows yourself." }
  }
  if (-not (Ask "  Download it now (git, about 20 MB)?")) { Fail "pcrecomp is required at $Toolkit." }
  Run "Cloning pcrecomp" @('git', 'clone', '--depth', '1', 'https://github.com/sp00nznet/pcrecomp', $Toolkit)
}
# The toolkit changes this game needs (in pcrecomp main),
# each found by a line it adds.
$need = @(@('the multi-module loader (modules32)', 'runtime\native32\modules32.c', 'native32_modules_map'),
          @('the presenter (runtime/present)', 'cmake\pcrecomp_present.cmake', 'pcrecomp_present'),
          @('the machine lock that takes turns (pcrecomp#306)', 'runtime\native32\native32.c', 'MACH_TURN_US'),
          @('the Mute of a title of its own (native32_session_mute)', 'runtime\native32\native32.h', 'native32_session_mute'),
          @('the controller as the mouse in the game''s own window', 'runtime\present\present_win.c', 'adopted_mouse'))
function Missing { @($need | Where-Object {
  $f = Join-Path $Toolkit $_[1]
  -not ((Test-Path $f) -and (Select-String -Path $f -Pattern $_[2] -SimpleMatch -Quiet)) } | ForEach-Object { $_[0] }) }
$missing = Missing
if ($missing) {
  Fail "your pcrecomp at $Toolkit is missing $($missing -join ', '). Update it (git -C `"$Toolkit`" pull), or point PCRECOMP at a checkout that has it."
}
Say "  pcrecomp: $Toolkit"

# Visual Studio 2022 or its Build Tools, with the C++ x86 compiler; CMake and
# Ninja ship inside that workload, so build.cmd needs nothing else.
function Find-VS {
  foreach ($p in @("${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe",
                   "$env:ProgramFiles\Microsoft Visual Studio\Installer\vswhere.exe")) {
    if (Test-Path $p) {
      $vs = & $p -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
      if ($vs) { return $vs }
    }
  }
  foreach ($d in (Get-ChildItem "$env:ProgramFiles\Microsoft Visual Studio\2022", "${env:ProgramFiles(x86)}\Microsoft Visual Studio\2022" -Directory -ErrorAction SilentlyContinue)) {
    if (Test-Path "$($d.FullName)\VC\Auxiliary\Build\vcvarsall.bat") { return $d.FullName }
  }
  return $null
}
if (-not (Find-VS)) {
  Say "  Visual Studio 2022 with the C++ tools is not installed. The recompiled game is C, and this is the compiler."
  if (-not (Ask "  Install the Visual Studio 2022 Build Tools with the C++ workload now (winget, about 3 GB)?")) { Fail "a C compiler (Visual Studio 2022 C++) is required." }
  if (-not (Get-Command winget -ErrorAction SilentlyContinue)) { Fail "winget is missing. Install Visual Studio 2022 Build Tools with 'Desktop development with C++' yourself." }
  Exec @('winget', 'install', '-e', '--id', 'Microsoft.VisualStudio.2022.BuildTools', '--accept-package-agreements', '--accept-source-agreements',
         '--override', '--quiet --wait --add Microsoft.VisualStudio.Workload.VCTools --includeRecommended') | Out-Null
  if (-not (Find-VS)) { Fail "the Build Tools did not install. Install Visual Studio 2022 with 'Desktop development with C++' yourself." }
}
Say "  C compiler: $(Find-VS)"

# ---------------------------------------------------------------- the disc
Step 2 "Taking the game from your disc"
# The folder with the game in it: the disc's SIMTUNES, or that folder itself.
function Find-Game($d) {
  foreach ($c in @((Join-Path $d 'SIMTUNES'), $d)) {
    if ((Test-Path (Join-Path $c 'SIMTUNES.EXE')) -and (Test-Path (Join-Path $c 'TUNERES.DAT'))) { return $c }
  }
  return $null
}
New-Item -ItemType Directory -Force 'work' | Out-Null
if (Test-Path 'game\SIMTUNES.EXE') { Say "  game\ already holds a copy (kept: your tunes are in it)." }
else {
  $Disc = $Disc.Trim('"', ' ')
  if (-not $Disc) {
    foreach ($l in [IO.DriveInfo]::GetDrives() | Where-Object { $_.DriveType -eq 'CDRom' -and $_.IsReady }) {
      if (Find-Game $l.RootDirectory.FullName) { $Disc = $l.RootDirectory.FullName; Say "  Found the disc in $Disc"; break }
    }
  }
  if (-not $Disc -and $Yes) { Fail "no disc found. Give -Disc <drive, .cue, .iso or folder>." }
  while (-not $Disc) { $Disc = (Read-Host "  Where is your disc? Its drive, its .cue or .iso, or a folder with its files").Trim('"', ' ') }
  $src = $null
  if (Test-Path $Disc -PathType Container) {
    $src = Find-Game $Disc
    if (-not $src) {   # a folder holding the image instead of the disc's files
      $img = @('*.cue', '*.iso') | ForEach-Object { Get-ChildItem $Disc -Recurse -Depth 2 -Filter $_ -ErrorAction SilentlyContinue } | Select-Object -First 1
      if (-not $img) { Fail "$Disc has no SIMTUNES\SIMTUNES.EXE, and no .cue or .iso either. Choose the SimTunes disc or its image." }
      $Disc = $img.FullName
    }
  }
  if (-not $src) { Run "Copying the game to game\" ($pyargs + @('tools\unpack.py', $Disc, 'game')) }
  else { Run "Copying the game to game\" @('cmd', '/d', '/c', "robocopy `"$($src.TrimEnd('\'))`" game /E /NFL /NDL /NJH /NJS /R:1 /W:1 & if errorlevel 8 (exit 1) else (exit 0)") }
  if (-not (Test-Path 'game\SIMTUNES.EXE')) { Fail "the copy to game\ did not finish." }
  Get-ChildItem game -Recurse -File | ForEach-Object { $_.IsReadOnly = $false }   # files from a CD are read-only
}

# ---------------------------------------------------------------- rebase
Step 3 "Gathering the modules (a few seconds)"
if ((Test-Path 'work\rebased\SIMTUNES.EXE') -and -not $Force) { Say "  Already done (skipping)." }
else { Run "Gathering" ($pyargs + @('tools\rebase.py')) }

# ---------------------------------------------------------------- catalog
Step 4 "Finding every function (under a minute)"
if ((Test-Path 'work\SIMTUNES.EXE.functions.json') -and -not $Force) { Say "  Already done (skipping)." }
else { Run "Disassembling SIMTUNES.EXE" ($pyargs + @('tools\catalog.py')) }

# ---------------------------------------------------------------- lift
Step 5 "Recompiling to C, then building build\simtunes.exe (a minute or two)"
if ((Test-Path 'src\recomp\gen\recomp_dispatch.c') -and -not $Force) { Say "  Lift already done (skipping)." }
else { Run "Lifting" ($pyargs + @('run_lift.py')) }
if ((Test-Path 'build\simtunes.exe') -and -not $Force) { Say "  Already built (skipping)." }
else {
  $env:CMAKE_ARGS = "-DPCRECOMP=$($Toolkit -replace '\\', '/')"
  Run "Compiling" @('cmd', '/d', '/c', "`"$Root\build.cmd`"")
}

# ---------------------------------------------------------------- shortcut
Step 6 "Making the shortcut"
$lnk = Join-Path $Root "SimTunes.lnk"
$sh = New-Object -ComObject WScript.Shell
$s = $sh.CreateShortcut($lnk)
$s.TargetPath = Join-Path $Root 'build\simtunes.exe'
$s.Arguments = '--run'
$s.WorkingDirectory = $Root
$s.IconLocation = (Join-Path $Root 'game\SIMTUNES.EXE') + ',0'
$s.Save()
Say "  $lnk"

if (-not (Test-Path $lnk)) { Fail "the shortcut was not made." }
Write-Host ""
Say "Done. Double-click 'SimTunes' in this folder to play." 'Green'
Pause-End
exit 0
