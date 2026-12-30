# Run against a launcher built with SIXM_RUNTIME_CONTROLLER pointing to FixtureController.ps1.
param([Parameter(Mandatory)][string]$LauncherDirectory,[Parameter(Mandatory)][string]$NativeClient)
$ErrorActionPreference='Stop'
$root=Join-Path ([IO.Path]::GetTempPath()) ('SixM launcher fixture '+[guid]::NewGuid())
$null=New-Item -ItemType Directory -Path $root
try {
    foreach ($asset in 'sixm_launcher.exe','msix_ui.dll','launcher_ui') {
        Copy-Item -LiteralPath (Join-Path $LauncherDirectory $asset) -Destination $root -Recurse
    }
    Copy-Item -LiteralPath $NativeClient -Destination (Join-Path $root 'sixm-client.exe')
    Copy-Item -LiteralPath "$PSScriptRoot/FixtureController.ps1" -Destination (Join-Path $root 'Private-Pair.ps1')
    Copy-Item -LiteralPath "$PSScriptRoot/FixtureHostSetup.ps1" -Destination (Join-Path $root 'Prepare-FreeroamHost.ps1')
    function Test-Window($profileDir,$profile,$scenario) {
        $launchArgs=@('--selftest','--offscreen','--scenario',$scenario,'--profile',('"{0}"' -f $profileDir))
        if ($profile) { $launchArgs+=@('--development-profile',$profile) }
        $proc=Start-Process -FilePath "$root/sixm_launcher.exe" -WindowStyle Hidden -PassThru -RedirectStandardOutput "$root/test.out" -RedirectStandardError "$root/test.err" -ArgumentList $launchArgs
        $null=$proc.Handle # Windows PowerShell 5.1 reports ExitCode only when the handle was opened while the process ran
        if (!$proc.WaitForExit(60000)) { $proc.Kill(); throw "Launcher fixture timed out for $profile" }
        if ($proc.ExitCode -ne 0) { throw "Launcher fixture failed for $profile ($($proc.ExitCode)): $(Get-Content -Raw -LiteralPath "$root/test.out") $(Get-Content -Raw -LiteralPath "$root/test.err")" }
    }
    foreach ($profile in 'A','B') {
        $profileDir=Join-Path $root "profile $profile"
        $hostDir=Join-Path $root "$profile/Larp"
        $gameDir=Join-Path $root "game $profile"
        $null=New-Item -ItemType Directory -Path $profileDir,$gameDir,"$hostDir/bin"
        $null=New-Item -ItemType File -Path "$hostDir/bin/larp.exe","$gameDir/game_scarlett_master.exe"
        $null=New-Item -ItemType Directory -Path "$hostDir/mods"
        $null=New-Item -ItemType File -Path "$hostDir/mods/ViceHook.dll","$hostDir/mods/sixm-larp-callback.asi","$hostDir/mods/ViceHook.remotepeds"
        $config=@{active_install='install-1'
            installs=@(@{id='install-1';name='Fixture host';host='larp';host_dir=$hostDir;game_dir=$gameDir})
            custom=@(@{id='custom-1';name='Fixture server';host='127.0.0.1';port=30120})}
        [IO.File]::WriteAllText("$profileDir/launcher.json",($config | ConvertTo-Json -Depth 5))
        Test-Window $profileDir $profile runtime-controller
        if (Get-ChildItem -LiteralPath $profileDir -Filter 'cancel-*') { throw "Stale cancellation file for $profile" }
    }
    Test-Window $profileDir '' runtime-account
    $setupProfile=Join-Path $root ('fresh profil'+[char]0xE9)
    $sourceHost=Join-Path $root 'original host/Larp'
    $null=New-Item -ItemType Directory -Path $setupProfile,"$sourceHost/bin"
    $null=New-Item -ItemType File -Path "$sourceHost/bin/larp.exe"
    $null=New-Item -ItemType Directory -Path "$sourceHost/mods"
    foreach ($name in 'ViceHook.dll','sixm-larp-callback.asi','ViceHook.remotepeds') {
        [IO.File]::WriteAllText("$sourceHost/mods/$name",'original')
    }
    [IO.File]::WriteAllText("$sourceHost/good.zip",'fixture')
    [IO.File]::WriteAllText("$sourceHost/bad.zip",'invalid')
    $config.installs[0].host_dir=$sourceHost
    [IO.File]::WriteAllText("$setupProfile/launcher.json",($config | ConvertTo-Json -Depth 5))
    Test-Window $setupProfile '' runtime-onboarding
    Test-Window $setupProfile '' runtime-onboarding-persist
    Remove-Item -LiteralPath "$setupProfile/hosts/install-1/sixm-host-profile.json"
    Test-Window $setupProfile '' runtime-missing-marker
    foreach ($name in 'ViceHook.dll','sixm-larp-callback.asi','ViceHook.remotepeds') {
        if ([IO.File]::ReadAllText("$sourceHost/mods/$name") -ne 'original') { throw 'Source host modified during setup' }
    }
    Add-Content -LiteralPath "$root/Private-Pair.ps1" -Value '# appended after build'
    Test-Window $profileDir $profile runtime-integrity
    Copy-Item -LiteralPath "$PSScriptRoot/FixtureController.ps1" -Destination "$root/Private-Pair.ps1" -Force
    [IO.File]::AppendAllText("$root/sixm-client.exe", "modified")
    Test-Window $profileDir $profile runtime-integrity
} finally {
    $expectedRoot=[IO.Path]::GetFullPath([IO.Path]::GetTempPath()).TrimEnd('\')
    if ((Split-Path -Parent $root) -eq $expectedRoot -and (Split-Path -Leaf $root) -match '^SixM launcher fixture [\da-f-]{36}$') {
        Remove-Item -LiteralPath $root -Recurse -Force
    }
}
