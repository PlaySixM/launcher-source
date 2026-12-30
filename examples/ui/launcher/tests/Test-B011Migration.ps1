# B011: an existing launcher profile (written by the launcher before B011) still loads, keeps its
# servers and favourites, and gains the new fields; a graphics.json from a newer launcher is used
# read-only and never overwritten; a malformed one is moved aside only on request.
#   .\Test-B011Migration.ps1 -Launcher <build output>\sixm_launcher.exe
param([Parameter(Mandatory)][string]$Launcher)
$ErrorActionPreference = 'Stop'
$root = Join-Path ([IO.Path]::GetTempPath()) ("sixm-b011-migration-" + [guid]::NewGuid())
$old = @'
{"schema":1,"settings":{"refresh_seconds":60},"favourites":["custom-3"],"recent":["custom-3"],
 "custom":[{"id":"custom-3","name":"Old server","host":"192.168.1.20","port":30120}],"last_server":"custom-3",
 "installs":[{"id":"install-7","name":"Old Larp","host":"larp","custom_name":"","host_dir":"","game_dir":""}],
 "active_install":"install-7","pins":{"addr:192.168.1.20:30120":"sha256/AAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAA="}}
'@
$cases = @{ newer = '{"schema":"sixm.graphics.v9","presets":[]}'; malformed = '{"schema":"sixm.graphics.v1",' }
$failed = 0
foreach ($case in $cases.Keys) {
    $dir = Join-Path $root $case
    New-Item -ItemType Directory -Force $dir | Out-Null
    [IO.File]::WriteAllText((Join-Path $dir 'launcher.json'), $old)
    [IO.File]::WriteAllText((Join-Path $dir 'graphics.json'), $cases[$case])
    $out = & $Launcher --selftest --offscreen --scenario migration --profile $dir 2>&1 | Out-String
    $doc = Get-Content -Raw (Join-Path $dir 'launcher.json') | ConvertFrom-Json
    $install = $doc.installs | Where-Object id -eq 'install-7'
    $ok = $out -match 'selftest PASS' -and $doc.next_install -ge 9 -and $install.graphics_overrides.reflex -eq 'on' -and
          $doc.favourites -contains 'custom-3' -and $doc.pins.'addr:192.168.1.20:30120'
    if ($case -eq 'newer') { $ok = $ok -and ((Get-Content -Raw (Join-Path $dir 'graphics.json')) -eq $cases.newer) }
    else { $ok = $ok -and @(Get-ChildItem $dir -Filter 'graphics.json.invalid-*').Count -eq 1 }
    Write-Host ("{0}: {1}" -f $case, $(if ($ok) { 'PASS' } else { 'FAIL' }))
    if (!$ok) { $failed++; Write-Host $out }
}
# Choices asked once (never download server content, a server's content answer, the save note): set in one run of the
# launcher, still set in the next.
$dir = Join-Path $root 'choices'
New-Item -ItemType Directory -Force $dir | Out-Null
[IO.File]::WriteAllText((Join-Path $dir 'launcher.json'), $old)
foreach ($step in 'choices-set', 'choices-kept') {
    $out = & $Launcher --selftest --offscreen --scenario $step --profile $dir 2>&1 | Out-String
    $doc = Get-Content -Raw (Join-Path $dir 'launcher.json') | ConvertFrom-Json
    $ok = $out -match 'selftest PASS' -and $doc.settings.save_notice_seen -eq $true -and $doc.stream_answers.'custom-3'.answer -eq 'required' -and
          $doc.settings.stream_never -eq ($step -eq 'choices-set')
    Write-Host ("{0}: {1}" -f $step, $(if ($ok) { 'PASS' } else { 'FAIL' }))
    if (!$ok) { $failed++; Write-Host $out }
}
Remove-Item -Recurse -Force $root
exit $failed
