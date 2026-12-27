param(
    [string]$ImGuiPath = (Join-Path $PSScriptRoot '.deps/imgui'),
    [string]$OutputDirectory = (Join-Path $PSScriptRoot 'build')
)

$ErrorActionPreference = 'Stop'
# Requires Git, MSVC C++ Build Tools, and a Windows SDK. Run ./build.ps1.
if (-not (Test-Path -LiteralPath $ImGuiPath)) {
    & git clone --branch v1.93.1 --depth 1 https://github.com/ocornut/imgui.git $ImGuiPath
    if ($LASTEXITCODE -ne 0) { throw 'Could not download Dear ImGui.' }
}
$imguiRoot = (Resolve-Path -LiteralPath $ImGuiPath).Path
$sources = @(
    'imgui.cpp', 'imgui_draw.cpp', 'imgui_tables.cpp', 'imgui_widgets.cpp',
    'backends\imgui_impl_dx11.cpp', 'backends\imgui_impl_win32.cpp'
) | ForEach-Object { (Resolve-Path -LiteralPath (Join-Path $imguiRoot $_)).Path }

$locator = Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio\Installer\vswhere.exe'
$toolchain = & $locator -latest -products '*' -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
if (-not $toolchain) { throw 'MSVC C++ Build Tools are not available.' }
$compilerSetup = Join-Path $toolchain 'VC\Auxiliary\Build\vcvars64.bat'
$compilerEnvironment = & $env:ComSpec /d /c "call `"$compilerSetup`" >nul && set"
if ($LASTEXITCODE -ne 0) { throw 'Could not load the MSVC compiler environment.' }
foreach ($line in $compilerEnvironment) {
    if ($line -match '^([^=]+)=(.*)$') { [Environment]::SetEnvironmentVariable($matches[1], $matches[2], 'Process') }
}

$buildRoot = (New-Item -ItemType Directory -Force -Path $OutputDirectory).FullName
$arguments = @(
    '/nologo', '/std:c++17', '/EHsc', '/O2', '/MT', '/W3', '/DIMGUI_DISABLE_DEMO_WINDOWS',
    "/I$imguiRoot", "/I$(Join-Path $imguiRoot 'backends')", (Join-Path $PSScriptRoot 'main.cpp')
) + $sources + @(
    '/Fe:clean-login.exe', '/link', '/SUBSYSTEM:WINDOWS', '/ENTRY:wmainCRTStartup',
    'd3d11.lib', 'dxgi.lib', 'd3dcompiler.lib', 'windowscodecs.lib',
    'ole32.lib', 'user32.lib', 'gdi32.lib', 'dwmapi.lib', 'imm32.lib'
)

Push-Location -LiteralPath $buildRoot
try {
    & cl.exe @arguments
    if ($LASTEXITCODE -ne 0) { throw 'Clean Login compilation failed.' }
} finally {
    Pop-Location
}

$fontOutput = (New-Item -ItemType Directory -Force -Path (Join-Path $buildRoot 'fonts')).FullName
Get-ChildItem -LiteralPath (Join-Path $PSScriptRoot 'fonts') -File | Copy-Item -Destination $fontOutput -Force
Write-Output (Join-Path $buildRoot 'clean-login.exe')
