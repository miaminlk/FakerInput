#Requires -RunAsAdministrator
$ErrorActionPreference = 'Stop'
$package = $env:FAKERINPUT_PACKAGE
if (!$package)
{
	$package = 'K:\TEM\FakerInput\umdf-build\package'
}
$kit_root = $env:WDKContentRoot
$sdk_root = "$([Environment]::GetFolderPath('ProgramFilesX86'))\Windows Kits\10"
if (!$kit_root)
{
	$kit_root = $sdk_root
}
$sign_tool = $env:FAKERINPUT_SIGNTOOL
if (!$sign_tool)
{
	$sign_tool = (Get-ChildItem "$sdk_root\bin\*\x64\signtool.exe" |
		Sort-Object { [version]$_.Directory.Parent.Name } | Select-Object -Last 1).FullName
}
$devcon = $env:FAKERINPUT_DEVCON
if (!$devcon)
{
	$devcon = (Get-ChildItem "$kit_root\tools\*\x64\devcon.exe" |
		Sort-Object { [version]$_.Directory.Parent.Name } | Select-Object -Last 1).FullName
}
if (!$sign_tool -or !$devcon)
{
	throw 'Windows SDK SignTool and WDK DevCon are required.'
}
$components = @('FakerInput.dll', 'FakerInput.inf', 'FakerInputUserSession.dll', 'FakerInputUserSession.inf', 'FakerInputUserMouse.dll', 'FakerInputUserMouse.inf')
foreach ($name in $components + @('FakerInput.cat'))
{
	if (!(Test-Path -LiteralPath (Join-Path $package $name)))
	{
		throw "Missing $name"
	}
}
$expected_hashes = @{}
foreach ($name in $components | Where-Object { $_.EndsWith('.dll') })
{
	$expected_hashes[$name] = (Get-FileHash -LiteralPath (Join-Path $package $name)).Hash
}
$subject = 'CN=FakerInput Local UMDF Build'
$cert = Get-ChildItem Cert:\LocalMachine\My -CodeSigningCert |
	Where-Object { $_.Subject -eq $subject -and $_.HasPrivateKey -and $_.NotAfter -gt (Get-Date) } |
	Sort-Object NotAfter -Descending | Select-Object -First 1
if (!$cert)
{
	$cert = New-SelfSignedCertificate -Type CodeSigningCert -Subject $subject -CertStoreLocation Cert:\LocalMachine\My -KeyExportPolicy NonExportable -HashAlgorithm SHA256 -KeyAlgorithm RSA -KeyLength 2048 -NotAfter (Get-Date).AddYears(3)
}
$certificate_file = "$package\FakerInputLocal.cer"
Export-Certificate -Cert $cert -FilePath $certificate_file | Out-Null
& $sign_tool sign /fd SHA256 /sm /s My /sha1 $cert.Thumbprint "$package\FakerInput.cat"
if ($LASTEXITCODE)
{
	throw 'Catalog signing failed.'
}
Import-Certificate -FilePath $certificate_file -CertStoreLocation Cert:\LocalMachine\Root | Out-Null
Import-Certificate -FilePath $certificate_file -CertStoreLocation Cert:\LocalMachine\TrustedPublisher | Out-Null
foreach ($name in $components)
{
	& $sign_tool verify /pa /c "$package\FakerInput.cat" (Join-Path $package $name)
	if ($LASTEXITCODE)
	{
		throw "Catalog verification failed for $name"
	}
}
$devices = @(Get-CimInstance Win32_PnPEntity |
	Where-Object { $_.Present -and $_.HardwareID -contains 'root\FakerInput' })
if ($devices.Count -gt 1)
{
	throw 'More than one root\FakerInput device exists.'
}
$operation = if ($devices.Count) { 'update' } else { 'install' }
& $devcon $operation "$package\FakerInput.inf" 'root\FakerInput'
$result = $LASTEXITCODE
if ($result -gt 1)
{
	throw "Driver installation failed ($result)."
}
$restart_required = $result -eq 1
foreach ($child in @(@('FakerInputUserSession', 'HID\FakerInput&Col05'), @('FakerInputUserMouse', 'HID\FakerInput&Col04')))
{
	& $devcon update (Join-Path $package ($child[0] + '.inf')) $child[1]
	$result = $LASTEXITCODE
	if ($result -gt 1)
	{
		throw "$($child[0]) installation failed ($result)."
	}
	$restart_required = $restart_required -or $result -eq 1
}
if ($restart_required)
{
	Write-Output 'Installation requires a restart before validation.'
}
else
{
	foreach ($name in $expected_hashes.Keys)
	{
		$actual_hash = (Get-FileHash -LiteralPath "$env:windir\System32\drivers\UMDF\$name").Hash
		if ($actual_hash -ne $expected_hashes[$name])
		{
			throw "Installed $name differs from the signed build."
		}
		Write-Output "Installed $name SHA256=$actual_hash"
	}
}
Write-Output "Trusted local publisher thumbprint=$($cert.Thumbprint)"
