$ErrorActionPreference = 'Stop'
$repo = Split-Path -Parent $PSScriptRoot
$build = 'K:\TEM\FakerInput\client-build'
$bin = "$build\client"
$sdk = "$([Environment]::GetFolderPath('ProgramFilesX86'))\Windows Kits\10"
$version = (Get-ChildItem "$sdk\Include" -Directory |
	Where-Object { Test-Path "$($_.FullName)\um\Windows.h" } |
	Sort-Object { [version]$_.Name } | Select-Object -Last 1).Name
$vs = & "$([Environment]::GetFolderPath('ProgramFilesX86'))\Microsoft Visual Studio\Installer\vswhere.exe" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
$vc = (Get-ChildItem "$vs\VC\Tools\MSVC" -Directory |
	Sort-Object { [version]$_.Name } | Select-Object -Last 1).FullName
$cl = "$vc\bin\Hostx64\x64\cl.exe"
New-Item -ItemType Directory -Path $bin -Force | Out-Null
$env:TEMP = $build
$env:TMP = $build
$env:INCLUDE = "$vc\include;$sdk\Include\$version\ucrt;$sdk\Include\$version\shared;$sdk\Include\$version\um"
$env:LIB = "$vc\lib\x64;$sdk\Lib\$version\ucrt\x64;$sdk\Lib\$version\um\x64"
[xml]$project = Get-Content -LiteralPath "$repo\FakerInput\FakerInput.vcxproj"
$release = @($project.Project.PropertyGroup.Version | Where-Object { $_ })[0]
& "$sdk\bin\$version\x64\rc.exe" /nologo "/fo$build\client.res" /d "FAKERINPUT_FILE_VERSION=$($release.Replace('.',','))" /d ('FAKERINPUT_VERSION_STRING="' + $release + '"') "$repo\client\client.rc"
if ($LASTEXITCODE)
{
	throw 'Client version resource build failed.'
}
$flags = @('/nologo','/O2','/MT','/W4','/WX','/utf-8','/D_WIN32_WINNT=0x0A00','/DUNICODE','/D_UNICODE')
& $cl @flags /LD "$repo\client\fakerinput_client.c" "$build\client.res" "/Fo$build\client.obj" "/Fe$bin\FakerInputClient.dll" /link "/IMPLIB:$bin\FakerInputClient.lib" SetupAPI.lib Cfgmgr32.lib Hid.lib User32.lib
if ($LASTEXITCODE)
{
	throw 'Client DLL build failed.'
}
Copy-Item -LiteralPath "$repo\client\fakerinput_client.h", "$repo\client\ctrl_v.c", "$repo\client\ctrl_v.ahk" -Destination $bin
& $cl @flags "$bin\ctrl_v.c" "$bin\FakerInputClient.lib" "/Fo$build\example.obj" "/Fe$build\ctrl_v.exe"
if ($LASTEXITCODE)
{
	throw 'Client C example build failed.'
}
Write-Output "Client SDK built in $bin"
