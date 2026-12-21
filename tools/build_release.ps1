$ErrorActionPreference = 'Stop'
& pwsh -NoProfile -File "$PSScriptRoot\build_umdf.ps1"
if ($LASTEXITCODE)
{
	throw 'Driver build failed.'
}
. "$PSScriptRoot\build_client.ps1"
& $cl @flags "$repo\tools\setup\bind_driver.c" "/Fo$build\bind_driver.obj" "/Fe$build\bind_driver.exe" /link SetupAPI.lib Newdev.lib
if ($LASTEXITCODE)
{
	throw 'Setup helper build failed.'
}

$package = 'K:\TEM\FakerInput\umdf-build\package'
$release = (Get-Item -LiteralPath "$bin\FakerInputClient.dll").VersionInfo.FileVersion
$name = "FakerInput-$release-x64"
$stage = Join-Path $build ([guid]::NewGuid().ToString('N'))
$folder = "$stage\$name"
New-Item -ItemType Directory -Path "$folder\driver", "$folder\client", "$repo\dist" -Force | Out-Null
Copy-Item -LiteralPath "$repo\tools\setup\manage.ps1", "$build\bind_driver.exe", "$repo\LICENSE" -Destination $folder
Copy-Item -LiteralPath "$repo\filter\LICENSE" -Destination "$folder\LICENSE-UMDF.txt"
Copy-Item -LiteralPath "$repo\filter\NOTICE" -Destination "$folder\NOTICE-UMDF.txt"
Copy-Item -LiteralPath "$repo\docs\client.md" -Destination "$folder\README.md"
foreach ($file in 'FakerInputClient.dll','FakerInputClient.lib','fakerinput_client.h','ctrl_v.c','ctrl_v.ahk')
{
	Copy-Item -LiteralPath "$bin\$file" -Destination "$folder\client"
}
foreach ($component in 'FakerInput','FakerInputUserMouse','FakerInputUserSession')
{
	if ((Get-Item -LiteralPath "$package\$component.dll").VersionInfo.FileVersion -ne $release)
	{
		throw "Mismatched component version in $component."
	}
	Copy-Item -LiteralPath "$package\$component.dll", "$package\$component.inf" -Destination "$folder\driver"
}
Copy-Item -LiteralPath "$package\FakerInput.cat" -Destination "$folder\driver"
$hashes = [ordered]@{}
foreach ($item in Get-ChildItem -LiteralPath "$folder\driver","$folder\client","$folder\bind_driver.exe" -File)
{
	$hashes[$item.FullName.Substring($folder.Length + 1)] = (Get-FileHash -LiteralPath $item.FullName).Hash
}
$hashes | ConvertTo-Json | Set-Content -LiteralPath "$folder\SHA256.json" -Encoding ascii
foreach ($action in 'install','status','rollback','uninstall')
{
	$launcher = @(
		'@echo off'
		('"%SystemRoot%\System32\WindowsPowerShell\v1.0\powershell.exe" -NoLogo -NoProfile -ExecutionPolicy RemoteSigned -File "%~dp0manage.ps1" ' + $action)
		'exit /b %errorlevel%'
	)
	$launcher | Set-Content -LiteralPath "$folder\$action.cmd" -Encoding ascii
}
$zip = "$repo\dist\$name.zip"
Compress-Archive -LiteralPath $folder -DestinationPath $zip -Force
Get-FileHash -LiteralPath $zip | Format-List Hash, Path
