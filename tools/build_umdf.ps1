$ErrorActionPreference = 'Stop'
$repo_root = Split-Path -Parent $PSScriptRoot
$build_root = 'K:\TEM\FakerInput\umdf-build'
$kit_root = $env:WDKContentRoot
$sdk_root = "$([Environment]::GetFolderPath('ProgramFilesX86'))\Windows Kits\10"
if (!$kit_root)
{
	$kit_root = $sdk_root
}
$version = (Get-ChildItem "$kit_root\Include" -Directory |
	Where-Object { Test-Path "$($_.FullName)\km\ntddk.h" } |
	Sort-Object { [version]$_.Name } | Select-Object -Last 1).Name
if (!$version)
{
	throw 'WDK not found. Set WDKContentRoot to the installed or extracted WDK.'
}
$vs_path = & "$([Environment]::GetFolderPath('ProgramFilesX86'))\Microsoft Visual Studio\Installer\vswhere.exe" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
if ($LASTEXITCODE -or !$vs_path)
{
	throw 'Visual C++ toolchain not found.'
}
$vc_path = (Get-ChildItem "$vs_path\VC\Tools\MSVC" -Directory |
	Sort-Object { [version]$_.Name } | Select-Object -Last 1).FullName
$compiler = "$vc_path\bin\Hostx64\x64"
$src = "$build_root\src"
$out = "$build_root\obj"
$package = "$build_root\package"
New-Item -ItemType Directory -Path $src, $out, $package -Force | Out-Null
Get-ChildItem "$repo_root\FakerInput" -File | Copy-Item -Destination $src
$env:TEMP = $build_root
$env:TMP = $build_root
# UMDF 2.31 is the latest framework supported by the target Windows 10.
$env:INCLUDE = "$out;$kit_root\Include\wdf\umdf\2.31;$vc_path\include;$sdk_root\Include\$version\ucrt;$sdk_root\Include\$version\shared;$kit_root\Include\$version\shared;$sdk_root\Include\$version\um;$kit_root\Include\$version\um;$kit_root\Include\$version\km"
$env:LIB = "$kit_root\Lib\wdf\umdf\x64\2.31;$vc_path\lib\x64;$sdk_root\Lib\$version\ucrt\x64;$sdk_root\Lib\$version\um\x64"
Set-Location -LiteralPath $src
& "$sdk_root\bin\$version\x64\tracewpp.exe" "-cfgdir:$sdk_root\bin\$version\WppConfig\Rev1" -scan:Trace.h "-odir:$out" Driver.c Device.c Queue.c
if ($LASTEXITCODE)
{
	throw 'TraceWPP failed.'
}
& "$sdk_root\bin\$version\x64\rc.exe" /nologo "/fo$out\version.res" FakerInput.rc
if ($LASTEXITCODE)
{
	throw 'Resource compilation failed.'
}
& "$compiler\cl.exe" /nologo /O2 /MT /c /GS /W3 /WX /utf-8 /D_AMD64_ /D_WIN32_WINNT=0x0A00 /DWINVER=0x0A00 /DNTDDI_VERSION=0x0A000000 /DUMDF_VERSION_MAJOR=2 /DUMDF_VERSION_MINOR=31 /DUMDF_USING_NTSTATUS /D_UNICODE /DUNICODE /D_WIN64 /DNDEBUG /DWPP_MACRO_USE_KM_VERSION_FOR_UM /DFAKERINPUT_USER_MOUSE "/Fo$out\\" Driver.c Device.c Queue.c util.c
if ($LASTEXITCODE)
{
	throw 'Compilation failed.'
}
& "$compiler\link.exe" /NOLOGO /DLL /MACHINE:X64 /INCLUDE:FxDriverEntryUm /DYNAMICBASE /NXCOMPAT /OPT:REF /OPT:ICF "/OUT:$package\FakerInput.dll" "/IMPLIB:$out\FakerInput.lib" "$out\Driver.obj" "$out\Device.obj" "$out\Queue.obj" "$out\util.obj" "$out\version.res" WdfDriverStubUm.lib ntdll.lib mincore.lib
if ($LASTEXITCODE)
{
	throw 'Linking failed.'
}
& "$sdk_root\bin\$version\x64\rc.exe" /nologo "/fo$out\umdf.res" "$repo_root\filter\umdf.rc"
if ($LASTEXITCODE)
{
	throw 'UMDF component resources failed.'
}
foreach ($component in @('Session', 'Mouse'))
{
	$source_name = 'umdf_' + $component.ToLowerInvariant()
	$binary_name = 'FakerInputUser' + $component
	& "$compiler\cl.exe" /nologo /O2 /MT /c /GS /W3 /WX /D_AMD64_ /D_WIN64 /D_WIN32_WINNT=0x0A00 /DWINVER=0x0A00 /DNTDDI_VERSION=0x0A000000 /DUMDF_VERSION_MAJOR=2 /DUMDF_VERSION_MINOR=31 /DUMDF_USING_NTSTATUS /D_UNICODE /DUNICODE "/Fo$out\$source_name.obj" "$repo_root\filter\$source_name.c"
	if ($LASTEXITCODE)
	{
		throw "$component compilation failed."
	}
	& "$compiler\link.exe" /NOLOGO /DLL /MACHINE:X64 /INCLUDE:FxDriverEntryUm /DYNAMICBASE /NXCOMPAT /OPT:REF /OPT:ICF "/OUT:$package\$binary_name.dll" "/IMPLIB:$out\$binary_name.lib" "$out\$source_name.obj" "$out\umdf.res" WdfDriverStubUm.lib ntdll.lib mincore.lib
	if ($LASTEXITCODE)
	{
		throw "$component linking failed."
	}
	Copy-Item -LiteralPath "$repo_root\filter\$binary_name.inf" -Destination $package
}
Copy-Item -LiteralPath .\FakerInput.inf -Destination "$package\FakerInput.inf"
[xml]$project = Get-Content -LiteralPath .\FakerInput.vcxproj
$driver_version = @($project.Project.PropertyGroup.Version | Where-Object { $_ })[0]
& "$kit_root\bin\$version\x64\stampinf.exe" -f "$package\FakerInput.inf" -a amd64 -u 2.31.0 -v $driver_version -d (Get-Date -Format 'MM/dd/yyyy')
if ($LASTEXITCODE)
{
	throw 'StampInf failed.'
}
& "$kit_root\bin\$version\x86\Inf2Cat.exe" "/driver:$package" /os:10_X64
if ($LASTEXITCODE)
{
	throw 'Catalog generation failed.'
}
Get-ChildItem $package -File | Get-FileHash | Format-Table Hash, Path -AutoSize
