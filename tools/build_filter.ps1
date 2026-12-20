$ErrorActionPreference = 'Stop'
$repo_root = Split-Path -Parent $PSScriptRoot
$build_root = 'K:\TEM\FakerInput\filter-build'
$program_files_x86 = [Environment]::GetFolderPath('ProgramFilesX86')
$kit_root = $env:WDKContentRoot
if (!$kit_root)
{
	$kit_root = "$program_files_x86\Windows Kits\10"
}
$sdk_root = "$program_files_x86\Windows Kits\10"
$version = (Get-ChildItem "$kit_root\Include" -Directory |
	Where-Object { Test-Path "$($_.FullName)\km\ntddk.h" } |
	Sort-Object { [version]$_.Name } | Select-Object -Last 1).Name
if (!$version)
{
	throw 'WDK not found. Install WDK or set WDKContentRoot to its extracted content directory.'
}
# KMDF 1.31 is the runtime shipped with the target Windows 10 2004+.
$wdf_version = '1.31'
$vs_path = & "$program_files_x86\Microsoft Visual Studio\Installer\vswhere.exe" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
if ($LASTEXITCODE -or !$vs_path)
{
	throw 'Visual C++ toolchain not found.'
}
$vc_path = (Get-ChildItem "$vs_path\VC\Tools\MSVC" -Directory |
	Sort-Object { [version]$_.Name } | Select-Object -Last 1).FullName
$compiler = "$vc_path\bin\Hostx64\x64"
$out = "$build_root\obj"
$package = "$build_root\package"
New-Item -ItemType Directory -Path $out, $package -Force | Out-Null
$env:TEMP = $build_root
$env:TMP = $build_root
$env:INCLUDE = "$kit_root\Include\wdf\kmdf\$wdf_version;$kit_root\Include\$version\km;$kit_root\Include\$version\km\crt;$sdk_root\Include\$version\shared;$vc_path\include"
$env:LIB = "$kit_root\Lib\wdf\kmdf\x64\$wdf_version;$kit_root\Lib\$version\km\x64"
Set-Location -LiteralPath $build_root
& "$sdk_root\bin\$version\x64\rc.exe" /nologo "/I$sdk_root\Include\$version\um" "/I$sdk_root\Include\$version\shared" "/fo$out\filter.res" "$repo_root\filter\filter.rc"
if ($LASTEXITCODE)
{
	throw 'Resource compilation failed.'
}
& "$compiler\cl.exe" /nologo /c /kernel /Zl /O2 /GS /W3 /WX /wd4055 /wd4152 /D_AMD64_ /D_WIN64 /D_WIN32_WINNT=0x0A00 /DWINVER=0x0A00 /DNTDDI_VERSION=0x0A000008 /DKMDF_VERSION_MAJOR=1 /DKMDF_VERSION_MINOR=31 "/Fo$out\filter.obj" "$repo_root\filter\fakerinput_filter.c"
if ($LASTEXITCODE)
{
	throw 'Kernel compilation failed.'
}
& "$compiler\link.exe" /NOLOGO /DRIVER /SUBSYSTEM:NATIVE /MACHINE:X64 /ENTRY:FxDriverEntry /INCLUDE:FxDriverEntry /NODEFAULTLIB /DYNAMICBASE /NXCOMPAT /OPT:REF /OPT:ICF /INTEGRITYCHECK "/OUT:$package\FakerInputFilter.sys" "$out\filter.obj" "$out\filter.res" WdfDriverEntry.lib WdfLdr.lib ntoskrnl.lib hal.lib BufferOverflowK.lib
if ($LASTEXITCODE)
{
	throw 'Kernel linking failed.'
}
Copy-Item -LiteralPath "$repo_root\filter\FakerInputMouse.inf", "$repo_root\filter\FakerInputSession.inf" -Destination $package
& "$kit_root\bin\$version\x86\Inf2Cat.exe" "/driver:$package" /os:10_X64
if ($LASTEXITCODE)
{
	throw 'Catalog generation failed.'
}
Get-ChildItem $package -File | Get-FileHash | Format-Table Hash, Path -AutoSize
