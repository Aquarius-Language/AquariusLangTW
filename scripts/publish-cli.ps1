# Publishes the aqua distribution layout: the self-contained compiler and everything it builds applications from.
#   dist/aqua/
#     aqua(.exe) + compiler files   the CLI (self-contained .NET publish, ReadyToRun; with -NativeAot one native aqua(.exe))
#     runtime/<target>/              runtime packs from .native-build/install (scripts/build-runtime.ps1)
#     web-glue/                      the web glue (the JavaScript of exported sites)
#     libraries/<name>/              each default library's aqua.toml, aqua/ sources, README and docs/ (what the compiler reads)
#     sdk/                           runtime/sdk: headers, CMake modules and toolchain files for external library authors
#     scripts/                       the toolchain pins and installers the SDK's toolchain files use
#     examples/                      the example tree
#     <tool>(.exe), wellplay/, ...   tools written in AquariusLang (tools/<name>/build.ps1), such as aqua_wellplay
#   scripts/publish-cli.ps1 [-Runtime win-x64|linux-x64] [-Output dist/aqua] [-Packs windows-x64,web,...] [-NativeAot]
# -NativeAot compiles the compiler ahead of time into one native executable that starts without loading .NET (about
# 40 ms sooner per command). .NET links it with the platform's linker: on Windows, Visual Studio's C++ tools (link.exe and
# the Windows SDK; CLAUDE.md rule 7 allows them for this alone), on Linux and macOS the system's clang.
param([string]$Dotnet = 'dotnet', [string]$Runtime = 'win-x64', [string]$Output = 'dist/aqua', [string[]]$Packs = @(), [switch]$NativeAot)
$ErrorActionPreference = 'Stop'
$repository = [IO.Path]::GetFullPath((Join-Path $PSScriptRoot '..'))
$Packs = @($Packs | ForEach-Object { $_ -split ',' } | Where-Object { $_ })
if (-not [IO.Path]::IsPathRooted($Output)) { $Output = Join-Path $repository $Output }
$Output = [IO.Path]::GetFullPath($Output)
if (-not $Output.StartsWith($repository, [StringComparison]::OrdinalIgnoreCase) -or $Output -eq $repository) { throw "Publish inside the repository (dist/...), not $Output." }
if (Test-Path -LiteralPath $Output) { Remove-Item -LiteralPath $Output -Recurse -Force }

$compilation = if ($NativeAot) { @('-p:PublishAot=true', '-p:PublishReadyToRun=false') } else { @('-p:PublishSingleFile=false', '-p:PublishTrimmed=false') }
if ($NativeAot -and [IO.Path]::DirectorySeparatorChar -eq '\') {
    # .NET's ILCompiler finds Visual Studio's linker through vswhere, which Visual Studio installs outside PATH.
    $installer = Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio\Installer'
    if (-not (Test-Path -LiteralPath (Join-Path $installer 'vswhere.exe'))) { throw 'Native AOT on Windows needs Visual Studio with the C++ build tools (vswhere.exe was not found).' }
    $env:PATH = $installer + [IO.Path]::PathSeparator + $env:PATH
}
& $Dotnet publish (Join-Path $repository 'compiler/AquariusCli/AquariusCli.csproj') -c Release -r $Runtime --self-contained true `
    @compilation -p:DebugType=None -p:DebugSymbols=false --nologo -o $Output
if ($LASTEXITCODE -ne 0) { throw 'Publishing the compiler failed.' }
# The native linker's debug symbols are for debugging the compiler itself, not part of the distribution.
if ($NativeAot) { Get-ChildItem -LiteralPath $Output -Filter *.pdb | Remove-Item -Force }

function Copy-Folder([string]$Source, [string]$Destination) {
    New-Item -ItemType Directory -Path (Split-Path $Destination) -Force | Out-Null
    Copy-Item -LiteralPath $Source -Destination $Destination -Recurse -Force
}
# Runtime packs: every installed target (and flavour such as windows-x64-cuda), or the ones named.
# They are where build-runtime.ps1 installs them: AQUARIUS_NATIVE_BUILD moves .native-build (toolchain.ps1).
$installed = Join-Path ($(if ($env:AQUARIUS_NATIVE_BUILD) { $env:AQUARIUS_NATIVE_BUILD } else { Join-Path $repository '.native-build' })) 'install'
$available = if (Test-Path -LiteralPath $installed) { @(Get-ChildItem -LiteralPath $installed -Directory | ForEach-Object Name) } else { @() }
if ($Packs.Count) {
    foreach ($pack in $Packs) { if ($available -notcontains $pack) { throw "The $pack runtime pack is not built (scripts/build-runtime.ps1 -Targets $pack)." } }
} else { $Packs = $available }
if (-not $Packs.Count) { throw 'No runtime pack is built: run scripts/build-runtime.ps1 first.' }
foreach ($pack in $Packs) { Copy-Folder (Join-Path $installed $pack) (Join-Path $Output "runtime/$pack") }

Copy-Folder (Join-Path $repository 'web-glue') (Join-Path $Output 'web-glue')
Copy-Folder (Join-Path $repository 'runtime/sdk') (Join-Path $Output 'sdk')
New-Item -ItemType Directory -Path (Join-Path $Output 'scripts') -Force | Out-Null
foreach ($file in @('toolchain.json', 'toolchain.ps1', 'install-toolchain.ps1', 'install-toolchain.sh', 'build-wabt.cmake')) {
    Copy-Item -LiteralPath (Join-Path $repository "scripts/$file") -Destination (Join-Path $Output 'scripts')
}
foreach ($library in Get-ChildItem -LiteralPath (Join-Path $repository 'libraries') -Directory) {
    if (-not (Test-Path -LiteralPath (Join-Path $library.FullName 'aqua.toml'))) { continue }
    $destination = Join-Path $Output "libraries/$($library.Name)"
    New-Item -ItemType Directory -Path $destination -Force | Out-Null
    foreach ($file in @('aqua.toml', 'README.md', 'LICENSE')) {
        $path = Join-Path $library.FullName $file
        if (Test-Path -LiteralPath $path) { Copy-Item -LiteralPath $path -Destination $destination }
    }
    foreach ($folder in @('aqua', 'docs')) {
        if (Test-Path -LiteralPath (Join-Path $library.FullName $folder)) { Copy-Folder (Join-Path $library.FullName $folder) (Join-Path $destination $folder) }
    }
}
Copy-Folder (Join-Path $repository 'examples') (Join-Path $Output 'examples')
Copy-Item -LiteralPath (Join-Path $repository 'LICENSE') -Destination $Output

$aqua = Join-Path $Output $(if ($Runtime.StartsWith('win-')) { 'aqua.exe' } else { 'aqua' })
& $aqua --help | Out-Null
if ($LASTEXITCODE -ne 0) { throw 'The published aqua does not start.' }

# Tools written in AquariusLang (tools/<name>/, each its own repository as a submodule) build with the aqua just
# published and land beside it: tools/<name>/build.ps1 -Aqua <aqua> -Output <package>. They need the web pack for
# their pages; a submodule that is not checked out is skipped.
foreach ($tool in Get-ChildItem -LiteralPath (Join-Path $repository 'tools') -Directory -ErrorAction SilentlyContinue) {
    $build = Join-Path $tool.FullName 'build.ps1'
    if (-not (Test-Path -LiteralPath $build)) { Write-Warning "tools/$($tool.Name) is not checked out (git submodule update --init --recursive); skipped."; continue }
    if (-not (Test-Path -LiteralPath (Join-Path $Output 'runtime/web'))) { Write-Warning "tools/$($tool.Name) needs the web runtime pack; skipped."; continue }
    & $build -Aqua $aqua -Output $Output
    if (-not $?) { throw "Building tools/$($tool.Name) failed." }
}
Write-Host "Published $Output (runtime packs: $($Packs -join ', '))"
