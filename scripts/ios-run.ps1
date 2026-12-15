# Builds an application .wasm into an iOS simulator application with this checkout's compiler (aqua build --target ios
# --simulator true) and runs it on a simulator: the program's standard output and errors are printed, and the exit status
# is 0 once it finished (the output says how it went). Test helper for runtime and library work on a
# Mac with Xcode and an iOS simulator runtime; exported applications are built by the compiler's iOS build target.
#   scripts/ios-run.ps1 app.wasm [-Device 'iPhone 18 Pro'] [-Environment @{ AQUARIUS_GRAPHICS_FRAMES = '3' }]
param(
    [Parameter(Mandatory)][string]$Program,
    [string]$Device = '',                                       # a simulator's name or UDID; default: the first booted, else the first iPhone
    [string]$Compiler = '',                                     # aqua.dll (default: this checkout's Debug build)
    [string]$BundleId = 'org.aquariuslang.test.run',
    [hashtable]$Environment = @{},
    [int]$TimeoutSeconds = 120,
    [switch]$Keep                                               # leave the application installed
)
$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot 'toolchain.ps1')
if (-not $IsMacOS) { throw 'iOS simulator runs need a Mac with Xcode.' }
if (-not $Compiler) { $Compiler = Join-Path $AquaToolchain.Repository 'compiler/AquariusCli/bin/Debug/net8.0/aqua.dll' }

# The simulator: the named one, else a booted one, else the first available iPhone; booted if needed.
$devices = (& xcrun simctl list devices available --json | ConvertFrom-Json).devices.PSObject.Properties |
    ForEach-Object { $_.Value } | Where-Object { $_ }
$simulator = if ($Device) { $devices | Where-Object { $_.name -eq $Device -or $_.udid -eq $Device } | Select-Object -First 1 }
    else { ($devices | Where-Object state -eq 'Booted' | Select-Object -First 1) ?? ($devices | Where-Object name -like 'iPhone*' | Select-Object -First 1) }
if (-not $simulator) { throw 'No iOS simulator is available: install one with xcodebuild -downloadPlatform iOS.' }
if ($simulator.state -ne 'Booted') { & xcrun simctl boot $simulator.udid | Out-Null; & xcrun simctl bootstatus $simulator.udid -b | Out-Null }

$work = Join-Path ([IO.Path]::GetTempPath()) ('aquarius-ios-run-' + [Guid]::NewGuid().ToString('N'))
New-Item -ItemType Directory -Path $work | Out-Null
try {
    $app = Join-Path $work 'AquariusTest.app'
    & dotnet $Compiler build $Program --target ios --simulator true --bundle-id $BundleId -o $app | Out-Null
    if ($LASTEXITCODE -ne 0) { throw "Building the iOS application failed (exit $LASTEXITCODE)." }
    & xcrun simctl install $simulator.udid $app
    if ($LASTEXITCODE -ne 0) { throw 'Installing the application on the simulator failed.' }
    # simctl writes the application's standard output and error to files of its own (--stdout/--stderr): --console lost the
    # output or the exit now and then on CI runners (an empty capture or a timeout), --console-pty merges the two streams.
    # The files must be in the application's data container, the only host folder the simulated app may write.
    $container = (& xcrun simctl get_app_container $simulator.udid $BundleId data | Out-String).Trim()
    if ($LASTEXITCODE -ne 0 -or -not $container) { throw 'Finding the application''s data container failed.' }
    $outputFile = Join-Path $container 'tmp/aquarius-stdout.txt'; $errorFile = Join-Path $container 'tmp/aquarius-stderr.txt'
    New-Item -ItemType Directory -Path (Split-Path $outputFile) -Force | Out-Null
    Remove-Item -LiteralPath $outputFile, $errorFile -Force -ErrorAction SilentlyContinue  # left by a -Keep run
    # SIMCTL_CHILD_* variables reach the application.
    foreach ($key in $Environment.Keys) { [Environment]::SetEnvironmentVariable("SIMCTL_CHILD_$key", [string]$Environment[$key]) }
    $launched = (& xcrun simctl launch "--stdout=$outputFile" "--stderr=$errorFile" --terminate-running-process $simulator.udid $BundleId | Out-String).Trim()
    if ($LASTEXITCODE -ne 0 -or $launched -notmatch ": (\d+)$") { throw "Launching the application failed: $launched" }
    # Without --console simctl returns at once with "<bundle id>: <pid>"; a simulated application is a process of this
    # Mac, so its exit is awaited here.
    $application = Get-Process -Id ([int]$Matches[1]) -ErrorAction SilentlyContinue
    if ($application -and -not $application.WaitForExit($TimeoutSeconds * 1000)) {
        & xcrun simctl terminate $simulator.udid $BundleId 2>$null | Out-Null
        throw "The application did not finish within $TimeoutSeconds s."
    }
    # Its standard error (a runtime error's location and call stack) goes to standard error, like the desktop launcher's.
    $read = { param($path) if (Test-Path -LiteralPath $path) { [IO.File]::ReadAllText($path).Replace("`r`n", "`n") } else { '' } }
    [Console]::Out.Write((& $read $outputFile))
    [Console]::Error.Write((& $read $errorFile))
    exit 0
} finally {
    if (-not $Keep) { & xcrun simctl uninstall $simulator.udid $BundleId 2>$null | Out-Null }
    Remove-Item -LiteralPath $work -Recurse -Force -ErrorAction SilentlyContinue
}
