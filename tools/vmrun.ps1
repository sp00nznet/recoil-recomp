# tools/vmrun.ps1: one muted run on a netlab test VM, started over SSH. The
# game is at -Game (unpacked from <Game>.tar on the first run), the host at
# -Exe. The host's own arguments are read from <Out>\<Name>.args (one line:
# quoting through ssh mangles them). Output goes to <Out>\<Name>.log (and the
# --shot files it names); the run is stopped after -Secs whatever happens.
# -Desktop: on the VM's logged-on desktop through a scheduled task (a process
# started over SSH is in session 0, where Direct3D finds no adapter); without
# it the host runs --headless, on a desktop of its own.
#   powershell -File vmrun.ps1 -Name boot -Secs 90 [-Desktop]
param([string]$Name = 'run', [int]$Secs = 90, [switch]$Desktop,
      [string]$Game = 'C:\netlab\recoilgame', [string]$Exe = 'C:\netlab\recoil-run\recoil.exe',
      [string]$Out = 'C:\netlab\recoil-run')
$env:PCRECOMP_MUTE = '1'
if (-not (Test-Path "$Game\Recoil.exe") -and (Test-Path "$Game.tar")) {
    New-Item -ItemType Directory -Force $Game | Out-Null
    tar -xf "$Game.tar" -C $Game
}
$log = Join-Path $Out "$Name.log"
$extra = ''
$argFile = Join-Path $Out "$Name.args"
if (Test-Path $argFile) { $extra = (Get-Content $argFile -Raw).Trim() }
$t0 = Get-Date
if ($Desktop) {
    $cmd = Join-Path $Out 'run-desktop.cmd'
    Set-Content $cmd -Encoding ascii ("@set PCRECOMP_MUTE=1`r`n@cd /d `"$Out`"`r`n" +
        "@`"$Exe`" --run --game `"$Game`" $extra > `"$log`" 2> `"$log.err`"`r`n")
    schtasks /Create /TN netlab-recoil /TR $cmd /SC ONCE /ST 23:59 /IT /F | Out-Null
    schtasks /Run /TN netlab-recoil | Out-Null
    Start-Sleep 5
    while (((Get-Date) - $t0).TotalSeconds -lt $Secs -and (Get-Process recoil -ErrorAction SilentlyContinue)) { Start-Sleep 2 }
    Get-Process recoil -ErrorAction SilentlyContinue | Stop-Process -Force -ErrorAction SilentlyContinue
    schtasks /End /TN netlab-recoil 2>$null | Out-Null
    schtasks /Change /TN netlab-recoil /DISABLE 2>$null | Out-Null   # else its 23:59 trigger starts the game again
    Start-Sleep 1
    Add-Content $log ("[vmrun] desktop run ended after {0:n0} s" -f ((Get-Date) - $t0).TotalSeconds)
    exit 0
}
$a = "--run --headless --game `"$Game`" $extra"
$p = Start-Process -FilePath $Exe -ArgumentList $a -WorkingDirectory $Out -PassThru -NoNewWindow `
     -RedirectStandardOutput $log -RedirectStandardError "$log.err"
$null = $p.Handle   # else ExitCode reads empty after the wait
if (-not $p.WaitForExit($Secs * 1000)) {
    Add-Content $log "[vmrun] still running after $Secs s: stopped"
}
# The host and its headless child.
Get-Process recoil -ErrorAction SilentlyContinue | Stop-Process -Force -ErrorAction SilentlyContinue
Add-Content $log ("[vmrun] exit {0} after {1:n0} s" -f $p.ExitCode, ((Get-Date) - $t0).TotalSeconds)
