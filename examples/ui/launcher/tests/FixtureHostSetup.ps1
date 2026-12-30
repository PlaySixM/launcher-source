param([string]$ReleaseZip,[string]$GameDirectory,[string]$SaveHost,[string]$Destination,[string]$RuntimeManifestSha256)
$ErrorActionPreference='Stop'
[Console]::OutputEncoding=[Text.UTF8Encoding]::new($false)
function Result($data) { [Console]::WriteLine(($data | ConvertTo-Json -Compress)) }
if ($RuntimeManifestSha256 -notmatch '^[a-f0-9]{64}$' -or
    !(Test-Path -LiteralPath "$GameDirectory/game_scarlett_master.exe") -or
    !(Test-Path -LiteralPath "$SaveHost/bin/larp.exe") -or (Get-Content -Raw -LiteralPath $ReleaseZip).Trim() -ne 'fixture') {
    Result @{event='host_prepare_failed';message='Fixture archive or source mismatch.'}
    exit 2
}
$hostDir=Join-Path $Destination 'Larp'
$null=New-Item -ItemType Directory -Force -Path "$hostDir/bin","$hostDir/mods"
Copy-Item -LiteralPath "$SaveHost/bin/larp.exe" -Destination "$hostDir/bin/larp.exe"
foreach ($entry in 'ViceHook.dll','sixm-larp-callback.asi','ViceHook.remotepeds') {
    [IO.File]::WriteAllText("$hostDir/mods/$entry",'fixture')
}
[IO.File]::WriteAllText("$hostDir/game-dir.txt",$GameDirectory)
$marker=@{schema=1;game=$GameDirectory;save_host=$SaveHost;archive_sha256=('0'*64)}
[IO.File]::WriteAllText("$Destination/sixm-host-profile.json",($marker|ConvertTo-Json -Compress))
Result @{event='host_prepared';host_dir=$hostDir;profile_root=$Destination}
