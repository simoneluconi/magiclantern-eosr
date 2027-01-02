<#
Tests on Windows, on virtual disks (.vhd files) made here. Nothing else is written, and no other disk is touched.
Attaching a .vhd needs administrator rights: run it in a PowerShell opened with "Run as administrator".

  GOOS=windows go build -tags testdevices -o mli-test.exe .        (on any system)
  powershell -ExecutionPolicy Bypass -File test\windows\test.ps1 -Binary mli-test.exe -Zips <folder with the v0.6.2 and v0.6.3 zips> -Reference testdata\edit_card_flags.py [-AskUac]

Without -AskUac no window opens: the app runs with the same rights. With -AskUac it runs as a normal user and has to
ask, as with a real card: somebody must click Yes. In both cases look if Windows opens windows of its own (AutoPlay,
"You need to format the disk") and note them.
#>
param([Parameter(Mandatory)][string]$Binary, [Parameter(Mandatory)][string]$Zips, [Parameter(Mandatory)][string]$Reference, [switch]$AskUac)
$ErrorActionPreference = 'Stop'
$Binary = (Resolve-Path $Binary).Path; $Zips = (Resolve-Path $Zips).Path; $Reference = (Resolve-Path $Reference).Path
if (-not ([Security.Principal.WindowsPrincipal][Security.Principal.WindowsIdentity]::GetCurrent()).IsInRole('Administrators')) { throw 'Run it as administrator' }
$dir = Join-Path $env:TEMP ("mli-test-" + $PID)
New-Item -ItemType Directory $dir | Out-Null
$utf8 = New-Object Text.UTF8Encoding $false
function Check($ok, $what) { if (-not $ok) { throw "FAILED: $what" } }

function Get-FreeLetter { foreach ($c in 'TUVWXYZRSQ'.ToCharArray()) { if (-not (Test-Path "${c}:\") -and -not (Get-Volume -DriveLetter $c -ErrorAction SilentlyContinue)) { return [string]$c } }; throw 'no free letter' }

# The letter of our own file, asked to the system every time: never an old one
function Mount-Card($vhd, $letter) {
    Mount-DiskImage -ImagePath $vhd | Out-Null
    for ($i = 0; $i -lt 50; $i++) {
        $n = (Get-DiskImage -ImagePath $vhd).Number
        if ($null -ne $n) {
            $d = Get-Disk -Number $n
            Check ($d.BusType -eq 'File Backed Virtual' -and -not $d.IsSystem -and -not $d.IsBoot) 'not our disk'
            $p = Get-Partition -DiskNumber $n -ErrorAction SilentlyContinue | Where-Object DriveLetter
            if ($p -and $letter -and "$($p.DriveLetter):" -ne $letter) { Set-Partition -DiskNumber $n -PartitionNumber $p.PartitionNumber -NewDriveLetter $letter[0]; continue }
            if ($p) { $l = "$($p.DriveLetter):"; [IO.File]::WriteAllText("$Binary.testdisk", $l, $utf8); return $l }
        }
        Start-Sleep -Milliseconds 200
    }
    throw 'no drive letter'
}
function Dismount-Card($vhd) { if ((Get-DiskImage -ImagePath $vhd).Attached) { Dismount-DiskImage -ImagePath $vhd | Out-Null } }

function New-Card($name, $mb, $fs) {
    $vhd = Join-Path $dir "$name.vhd"; $l = Get-FreeLetter
    $script = Join-Path $dir 'diskpart.txt'
    # "create" and "select vdisk file=" only ever name this new file
    [IO.File]::WriteAllText($script, "create vdisk file=`"$vhd`" maximum=$mb type=expandable`r`nselect vdisk file=`"$vhd`"`r`nattach vdisk`r`nconvert mbr`r`ncreate partition primary`r`nformat fs=$fs label=EOS_DIGITAL quick`r`nassign letter=$l`r`n")
    $o = diskpart /s $script
    Check ($LASTEXITCODE -eq 0) ($o -join "`n")
    New-Item -ItemType Directory "${l}:\DCIM\100CANON" -Force | Out-Null
    Dismount-Card $vhd
    return $vhd
}

function Read-Start($letter) {
    $f = New-Object IO.FileStream((New-Object Microsoft.Win32.SafeHandles.SafeFileHandle([Native]::CreateFileW("\\.\$letter", 0x80000000L, 3, [IntPtr]::Zero, 3, 0, [IntPtr]::Zero), $true)), 'Read', 512)
    try { $b = New-Object byte[] 12288; $n = 0; while ($n -lt $b.Length) { $r = $f.Read($b, $n, 512); Check ($r -gt 0) 'short read'; $n += $r }; return , $b } finally { $f.Dispose() }
}
Add-Type @'
using System; using System.Runtime.InteropServices;
public static class Native { [DllImport("kernel32.dll", CharSet = CharSet.Unicode, SetLastError = true)]
public static extern IntPtr CreateFileW(string n, uint a, uint s, IntPtr p, uint c, uint f, IntPtr t); }
'@
function Check-Reference($letter, $before, $fs, [string[]]$flags) {
    $p = Join-Path $dir 'ref.bin'; [IO.File]::WriteAllBytes($p, $before)
    $o = python -I $Reference $p @flags; Check ($LASTEXITCODE -eq 0) ($o -join "`n")
    $want = [IO.File]::ReadAllBytes($p); $got = Read-Start $letter
    for ($i = 0; $i -lt $got.Length; $i++) {
        $moving = if ($fs -eq 'fat32') { $i -ge 512 -and $i -lt 1024 } else { $i -in 106, 107, 112 }
        if (-not $moving -and $got[$i] -ne $want[$i]) { throw "FAILED: byte $i is $($got[$i]), edit_card_flags.py writes $($want[$i])" }
    }
}

Add-Type -AssemblyName System.IO.Compression.FileSystem
function Get-Zip($v) { Join-Path $Zips "magiclantern-eosr-R6-1.9.0-v$v.zip" }
function Check-Files($letter, $v) {
    $z = [IO.Compression.ZipFile]::OpenRead((Get-Zip $v)); $sha = [Security.Cryptography.SHA256]::Create()
    try { foreach ($e in $z.Entries) { if ($e.FullName.EndsWith('/')) { continue }
            $s = $e.Open(); $a = [BitConverter]::ToString($sha.ComputeHash($s)); $s.Dispose()
            $b = [BitConverter]::ToString($sha.ComputeHash([IO.File]::ReadAllBytes("$letter\" + $e.FullName.Replace('/', '\')))); Check ($a -eq $b) $e.FullName } } finally { $z.Dispose() }
    $o = chkdsk $letter; Check ($LASTEXITCODE -eq 0) ("chkdsk: " + ($o -join "`n"))
    if ((fsutil fsinfo volumeinfo $letter) -match 'FAT32') { cmd /c "dir /x $letter\autoexec.bin" | Select-String 'autoexec' | ForEach-Object { "   $_" } }
}

$head = @{ 'X-Card-Installer' = '1' }
function Send-App($path, $body) { Invoke-RestMethod ($script:url + 'api/' + $path) -Method Post -Headers $head -Body $body -TimeoutSec 300 }
function Get-App($path) { Invoke-RestMethod ($script:url + 'api/' + $path) -TimeoutSec 300 }
function Send-Zip($v) { Invoke-RestMethod ($script:url + 'api/zip') -Method Post -Headers $head -InFile (Get-Zip $v) -ContentType 'application/zip' | Out-Null }
function Wait-Card([hashtable]$want) {
    Start-Sleep -Milliseconds 1200 # the app looks at the reader about once a second: not the card of before
    for ($i = 0; $i -lt 60; $i++) {
        $c = @((Get-App 'cards').cards)
        if ($c.Count -eq 1 -and -not ($want.Keys | Where-Object { $c[0].$_ -ne $want[$_] })) { return $c[0] }
        Start-Sleep -Milliseconds 500
    }
    throw "FAILED: wanted $($want | ConvertTo-Json -Compress), got $($c | ConvertTo-Json -Compress)"
}
# $do runs when the copy gets to the step that starts with $at; $problem: the error that must come
function Start-Job2($type, $card, $at, $do, $problem) {
    if ($at) { [IO.File]::WriteAllText($fault, 'each', $utf8) }
    Send-App 'job' (@{ type = $type; card = $card.id; port = 'R6.190'; force = $false } | ConvertTo-Json) | Out-Null
    do {
        if ($at -and (Test-Path "$fault.paused")) {
            if ($do -and [IO.File]::ReadAllText("$fault.paused").StartsWith($at)) { Remove-Item $fault; & $do | Out-Null; $do = $null }
            Remove-Item "$fault.paused"; Start-Sleep -Milliseconds 5; $j = @{ state = 'run' }; continue
        }
        Start-Sleep -Milliseconds $(if ($at) { 5 } else { 150 }); $j = Get-App 'job'
    } while ($j.state -eq 'run')
    Check (-not $do) "never got to $at"
    Write-Host "   $type $($j.state) $($j.problem.code) ejected=$($j.ejected)"
    if ($problem) { if ($j.state -ne 'error' -or $j.problem.code -notin $problem) { throw ("FAILED: wanted $problem`n" + (Get-App 'log')) }; return $j }
    if ($j.state -ne 'ok') { throw ("FAILED`n" + (Get-App 'log')) }
    return $j
}

$cards = @()
try {
    $fault = Join-Path $dir 'fault'; $env:MLI_TEST_FAULT = $fault
    $urlFile = Join-Path $dir 'url.txt'
    $cmd = Join-Path $dir 'app.cmd'
    [IO.File]::WriteAllText($cmd, "@`"$Binary`" --no-browser > `"$urlFile`"`r`n")
    if ($AskUac) { runas /trustlevel:0x20000 "cmd /c `"$cmd`"" | Out-Null } else { Start-Process cmd "/c `"$cmd`"" -WindowStyle Hidden }
    for ($i = 0; $i -lt 50 -and -not ((Test-Path $urlFile) -and (Get-Item $urlFile).Length); $i++) { Start-Sleep -Milliseconds 200 }
    $script:url = (Get-Content $urlFile -First 1).Trim()

    Write-Host '== first time, FAT32'
    $small = New-Card 'small' 8000 'fat32'; $cards += $small
    $l = Mount-Card $small; $before = Read-Start $l
    Send-Zip '0.6.2'
    Start-Job2 'unlock' (Wait-Card @{ kind = 'plain'; refuse = ''; refuseUnlock = '' }) | Out-Null
    Dismount-Card $small; $l = Mount-Card $small
    Check-Reference $l $before 'fat32' '--script'
    [IO.File]::WriteAllText("$l\BOOTFLAG.TXT", "fw signature: 0xe95feb0e (expected 0xe95feb0e)`nEnableBootDisk() called`n")
    Start-Job2 'install' (Wait-Card @{ bootflag = 'ok' }) | Out-Null
    Dismount-Card $small; $l = Mount-Card $small
    Check-Reference $l $before 'fat32' '--eos-develop', '--bootdisk'
    Check-Files $l '0.6.2'
    New-Item -ItemType Directory "$l\ML\SETTINGS" -Force | Out-Null; [IO.File]::WriteAllText("$l\ML\SETTINGS\magic.cfg", 'mine')

    Write-Host '== update, no question'
    Send-Zip '0.6.3'
    $j = Start-Job2 'install' (Wait-Card @{ kind = 'ml'; version = '0.6.2'; flags = 'on' }); Check (-not $j.marked) 'touched the first sectors'
    Dismount-Card $small; $l = Mount-Card $small
    Check-Files $l '0.6.3'; Check ([IO.File]::ReadAllText("$l\ML\SETTINGS\magic.cfg") -eq 'mine') 'settings'

    Write-Host '== repair'
    Remove-Item "$l\autoexec.bin"
    Start-Job2 'install' (Wait-Card @{ kind = 'broken' }) | Out-Null
    Dismount-Card $small; $l = Mount-Card $small; Check-Files $l '0.6.3'; Dismount-Card $small

    Write-Host '== another card, exFAT'
    $large = New-Card 'large' 64000 'exfat'; $cards += $large
    $l = Mount-Card $large; $before = Read-Start $l
    Start-Job2 'install' (Wait-Card @{ kind = 'plain'; refuse = '' }) | Out-Null
    Dismount-Card $large; $l = Mount-Card $large
    Check-Reference $l $before 'exfat' '--eos-develop', '--bootdisk'; Check-Files $l '0.6.3'
    Dismount-Card $large

    Write-Host '== another card takes its letter in the middle'
    $mine = New-Card 'mine' 4000 'fat32'; $other = New-Card 'other' 4000 'fat32'; $cards += $mine, $other
    $l = Mount-Card $other; $want = [BitConverter]::ToString((Read-Start $l)); Dismount-Card $other
    foreach ($when in 'write ML/', 'move ML/', 'move autoexec.bin') {
        $l = Mount-Card $mine
        Write-Host "   my card: $(cmd /c "vol $l" | Select-Object -Last 1)"
        Start-Job2 'install' (Wait-Card @{ refuse = '' }) $when { Dismount-Card $mine; Mount-Card $other $l } 'card-changed', 'card-gone' | Out-Null
        $c = Wait-Card @{ kind = 'plain'; empty = $true }; Check ($c.device -eq $l) 'the same letter'
        Check (-not (Test-Path "$l\ML") -and -not (Test-Path "$l\autoexec.bin")) 'the other card was written on'
        Check ([BitConverter]::ToString((Read-Start $l)) -eq $want) 'first sectors of the other card'
        Dismount-Card $other
    }
    $l = Mount-Card $mine; Start-Job2 'install' (Wait-Card @{ refuse = '' }) | Out-Null
    Dismount-Card $mine; $l = Mount-Card $mine; Check-Files $l '0.6.3'

    Write-Host '== another program has a file open for a moment, and for too long'
    Send-Zip '0.6.2'
    $busy = "$l\autoexec.bin"
    $wait = { Start-Process powershell "-NoProfile -Command `"`$f = [IO.File]::Open('$busy', 'Open', 'Read', 'None'); Start-Sleep $script:seconds; `$f.Dispose()`"" -WindowStyle Hidden; Start-Sleep 2 }
    $script:seconds = 7; Start-Job2 'install' (Wait-Card @{ version = '0.6.3' }) 'move autoexec.bin' $wait | Out-Null
    Dismount-Card $mine; $l = Mount-Card $mine; Check-Files $l '0.6.2'
    Send-Zip '0.6.3'
    $script:seconds = 25; Start-Job2 'install' (Wait-Card @{ version = '0.6.2' }) 'move autoexec.bin' $wait 'busy' | Out-Null
    Check (-not (Test-Path "$l\ML\modules\R6_190.sym")) 'symbols of another version'
    Start-Sleep 14
    Start-Job2 'install' (Wait-Card @{ kind = 'unfinished' }) | Out-Null
    Dismount-Card $mine; $l = Mount-Card $mine; Check-Files $l '0.6.3'
    Get-App 'log'
    Send-App 'quit' '{}' | Out-Null
    Write-Host 'ALL OK'
} catch {
    # what is really attached, and what is on it
    try { Write-Host (Get-App 'log') } catch { }
    foreach ($v in $cards) {
        $i = Get-DiskImage -ImagePath $v; Write-Host "$(Split-Path $v -Leaf): attached $($i.Attached), disk $($i.Number)"
        if ($i.Attached) {
            $x = "$((Get-Partition -DiskNumber $i.Number | Where-Object DriveLetter).DriveLetter):"
            Write-Host "   $x $(cmd /c "vol $x" | Select-Object -Last 1)"; Get-ChildItem -Recurse -Depth 2 "$x\" -Force -ErrorAction SilentlyContinue | Select-Object -First 30 | ForEach-Object { Write-Host "   $($_.FullName)" }
        }
    }
    throw
} finally {
    foreach ($v in $cards) { Dismount-Card $v }
    Get-Process | Where-Object { $_.Path -eq $Binary } | Stop-Process -Force -ErrorAction SilentlyContinue
    Start-Sleep 1
    Remove-Item -Recurse -Force $dir, "$Binary.testdisk" -ErrorAction SilentlyContinue
}
