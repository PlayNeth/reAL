# What does Microsoft Defender say of these files, and which part of them does it take for something bad?
#   Right-click: "Run with PowerShell".  Better as administrator (see below).
#   Every .dll, .exe and .zip in the folder "files" beside this is scanned with Defender's own command line (MpCmdRun.exe, nothing is
#   removed or sent by this script; Defender itself asks Microsoft as its settings say), and what it says is written to defender.txt.
#   A name that ends in "!ml" is a judgement of the file as a whole, by a model on Microsoft's side: there is no single part to point
#   at.  For any other name the file is cut shorter and shorter until Defender no longer minds, which gives the place.  The pieces are
#   written to a folder of their own in %TEMP%, which goes again; as administrator that folder is left out of Defender's live
#   protection meanwhile (and put back at the end), or it would take the pieces away before they can be scanned.
param([string]$Folder = (Join-Path $PSScriptRoot 'files'), [string]$Tool = '')
$out = Join-Path $PSScriptRoot 'defender.txt'
Set-Content -LiteralPath $out ("defender-check, " + (Get-Date -Format 'yyyy-MM-dd HH:mm'))
function Say($t) { Write-Host $t; Add-Content -LiteralPath $out $t }

if (-not $Tool) {
    $platform = Join-Path $env:ProgramData 'Microsoft\Windows Defender\Platform'
    $found = @(Get-ChildItem $platform -Directory -ErrorAction SilentlyContinue | Where-Object { $_.Name -match '^\d+(\.\d+){1,3}(-.*)?$' } | Sort-Object { [version]($_.Name -replace '-.*$', '') } -Descending |
               ForEach-Object { Join-Path $_.FullName 'MpCmdRun.exe' } | Where-Object { Test-Path $_ })
    $found += Join-Path $env:ProgramFiles 'Windows Defender\MpCmdRun.exe'
    $Tool = $found[0]
}
if (-not (Test-Path $Tool)) { Say 'Defender''s MpCmdRun.exe was not found.'; Read-Host 'Enter to close'; exit 1 }
try {
    $s = Get-MpComputerStatus -ErrorAction Stop
    Say ("Defender {0}, engine {1}, definitions {2}, live protection {3}" -f $s.AMProductVersion, $s.AMEngineVersion, $s.AntivirusSignatureVersion, $s.RealTimeProtectionEnabled)
    $cloud = (Get-MpPreference -ErrorAction Stop).MAPSReporting
    Say ("cloud protection {0}" -f $cloud)
    if (-not $cloud) { Say 'Cloud protection is off here: only the definitions on this PC are asked, and what others see from the cloud (names in "!ml") will not show.  Turn it on in Windows Security to ask that too.' }
} catch { Say 'Defender did not say which version it is.' }

# the threat's name, '' for none, $null if the scan did not work
function Scan($path) {
    $r = & $Tool -Scan -ScanType 3 -File $path -DisableRemediation 2>&1 | Out-String
    $script:last = $r
    if ($r -match '(?m)^\s*Threat\s*:\s*(\S.*?)\s*$') { return $Matches[1] }
    if ($LASTEXITCODE -eq 0) { return '' }
    return $null
}

$pieces = Join-Path ([IO.Path]::GetTempPath()) ('defender-check-' + $PID)
$admin = $false
try { $admin = ([Security.Principal.WindowsPrincipal][Security.Principal.WindowsIdentity]::GetCurrent()).IsInRole([Security.Principal.WindowsBuiltInRole]::Administrator) } catch { }
Say ("as administrator: {0}" -f $admin)
$left_out = $false
try {
    # (what a window closed halfway through left behind)
    $temp = [IO.Path]::GetTempPath().TrimEnd('\', '/')
    $ours = { param($path) (Split-Path $path) -eq $temp -and (Split-Path $path -Leaf) -match '^defender-check-(\d+)$' -and -not (Get-Process -Id $Matches[1] -ErrorAction SilentlyContinue) }
    Get-ChildItem -LiteralPath $temp -Directory -ErrorAction SilentlyContinue | Where-Object { & $ours $_.FullName } | Remove-Item -Recurse -Force -ErrorAction SilentlyContinue
    if ($admin) { try { (Get-MpPreference -ErrorAction Stop).ExclusionPath | Where-Object { $_ -and (& $ours $_) } | ForEach-Object { Remove-MpPreference -ExclusionPath $_ } } catch { } }
    New-Item -ItemType Directory -Force $pieces | Out-Null
    if ($admin) { try { Add-MpPreference -ExclusionPath $pieces -ErrorAction Stop; $left_out = $true } catch { Say 'The folder for the pieces could not be left out of the live protection.' } }
    if (-not $admin) { Say 'Not as administrator: Defender may announce "EICAR_Test_File" now. That is the harmless test file of this script.' }
    # is it scanning at all?  The harmless file every scanner is made to find (EICAR's), put together here so that this script is not taken for it
    $eicar = Join-Path $pieces 'eicar.com'
    $t = $null
    try { [IO.File]::WriteAllText($eicar, 'X5O!P%@AP[4\PZX54(P^)7CC)7}$' + 'EICAR-STANDARD-ANTI' + 'VIRUS-TEST-FILE!$H+H*'); $t = Scan $eicar } catch { }
    if ($t) { Say "test file: found ($t), so the scans work" } else { Say 'test file: NOT found, so "nothing found" below says nothing (as administrator?)' }
    $files = @(Get-ChildItem -LiteralPath $Folder -Recurse -File | Where-Object { $_.Extension -in '.dll', '.exe', '.zip' } | Sort-Object FullName)
    if (-not $files) { Say "There is nothing in $Folder." }
    foreach ($f in $files) {
        $name = $f.FullName.Substring($Folder.Length).TrimStart('\', '/')
        $threat = Scan $f.FullName
        if ($null -eq $threat) { Say "$name`: the scan did not work:"; Say ($script:last.Trim()); continue }
        if ($threat -eq '') { Say "$name`: nothing found"; continue }
        Say "$name`: $threat"
        if ($threat -match '!ml$') { Say '    (a judgement of the whole file: no single part to look for)'; continue }
        if ($f.Extension -eq '.zip') { continue }
        $b = [IO.File]::ReadAllBytes($f.FullName)
        $piece = Join-Path $pieces 'piece.bin'
        $lo = 0; $hi = $b.Length; $ok = $true          # (the first $lo bytes are fine, the first $hi are not)
        while ($hi - $lo -gt 1) {
            $mid = [int][math]::Floor(($lo + $hi) / 2)
            $c = New-Object byte[] $mid
            [Array]::Copy($b, $c, $mid)
            try { [IO.File]::WriteAllBytes($piece, $c) } catch { }
            if (-not (Test-Path $piece) -or (Get-Item $piece).Length -ne $mid) { Say '    the pieces are taken away by the live protection: run this as administrator'; $ok = $false; break }
            $t = Scan $piece
            if ($null -eq $t) { Say '    a scan did not work, so no place:'; Say ($script:last.Trim()); $ok = $false; break }
            if ($t -eq '') { $lo = $mid } else { $hi = $mid }
        }
        if (-not $ok) { continue }
        Say ("    from byte 0x{0:x} on (of 0x{1:x}); the 64 before it:" -f $hi, $b.Length)
        $from = [math]::Max(0, $hi - 64)
        for ($k = $from; $k -lt $hi; $k += 16) {
            $row = $b[$k..([math]::Min($k + 15, $hi - 1))]
            Say ("    {0:x8}  {1,-47}  {2}" -f $k, (($row | ForEach-Object { $_.ToString('x2') }) -join ' '), (-join ($row | ForEach-Object { if ($_ -ge 32 -and $_ -lt 127) { [char]$_ } else { '.' } })))
        }
    }
    # what Defender did with files of these names before
    try {
        $names = @($files | ForEach-Object { $_.Name } | Select-Object -Unique) + 'reAL'
        $threats = @{}; Get-MpThreat -ErrorAction Stop | ForEach-Object { $threats[$_.ThreatID] = $_.ThreatName }
        foreach ($d in Get-MpThreatDetection -ErrorAction Stop) {
            $which = @($d.Resources | Where-Object { $r = $_; $names | Where-Object { $r -like "*$_*" } } | ForEach-Object { Split-Path $_ -Leaf })
            if ($which) { Say ("before, {0:yyyy-MM-dd HH:mm}: {1}: {2}" -f $d.InitialDetectionTime, ($which -join ', '), $threats[$d.ThreatID]) }
        }
    } catch { }
} finally {
    # (the pieces first: the live protection looks into the folder again after the other)
    try { Remove-Item -Recurse -Force -LiteralPath $pieces -ErrorAction SilentlyContinue }
    finally { if ($left_out) { Remove-MpPreference -ExclusionPath $pieces } }
}
Say 'done'
Read-Host "Enter to close.  It is all in $out"
