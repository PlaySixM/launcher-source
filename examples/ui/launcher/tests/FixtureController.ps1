param([string]$Role,[switch]$LaunchHost,[switch]$WithUI,[string]$Address,[int]$Port,[string]$IsolatedHost,[string]$GameDirectory,[int]$LauncherPid,[switch]$LauncherStartsGame,[string]$CancelFile,[string]$LocalProfile,[string]$SessionFile)
$ErrorActionPreference='Stop'
function State($id,$message) {
    [Console]::WriteLine((@{event='launcher_state';state=$id;message=$message} | ConvertTo-Json -Compress))
}
if ($Role -ne 'Player' -or !$LaunchHost -or !$WithUI -or $Address -ne '127.0.0.1' -or $LocalProfile -notin 'A','B' -or
    (Split-Path -Leaf $IsolatedHost) -ne $LocalProfile -or !(Test-Path -LiteralPath $GameDirectory -PathType Container) -or
    $LauncherPid -le 0 -or $SessionFile -ne (Join-Path (Split-Path -Parent $IsolatedHost) 'session.json')) { exit 3 }
if ($Port -eq 3) {
    State admission_required 'Fixture requested account admission'
    if ([Console]::ReadLine() -ne '') { exit 7 }
    exit 2
}
if ($Port -eq 1) { State failed 'Fixture server unavailable'; exit 2 }
State waiting_for_runtime 'Waiting for fixture runtime'
if ($Port -ne 2) { State connected 'Fixture spawn acknowledged' }
$deadline=[DateTime]::UtcNow.AddSeconds(12)
while (!(Test-Path -LiteralPath $CancelFile)) {
    if ([DateTime]::UtcNow -gt $deadline) { exit 4 }
    Start-Sleep -Milliseconds 50
}
State disconnecting 'Fixture disconnected'
