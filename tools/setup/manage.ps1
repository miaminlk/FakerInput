#Requires -Version 5.1
#Requires -RunAsAdministrator
param([Parameter(Mandatory)][ValidateSet('install','status','rollback','uninstall')][string]$action)

$ErrorActionPreference = 'Stop'
$ProgressPreference = 'SilentlyContinue'
$root = Join-Path ([Environment]::GetFolderPath('ProgramFiles')) 'FakerInput Local'
$current = "$root\current"
$previous = "$root\previous"
$stage = "$root\staging"
$components = [ordered]@{
	FakerInput = 'root\FakerInput'
	FakerInputUserSession = 'HID\FakerInput&Col05'
	FakerInputUserMouse = 'HID\FakerInput&Col04'
}
$pnputil = "$env:windir\System32\pnputil.exe"

function invoke_pnp {
	& $pnputil @args | Out-Host
	if ($LASTEXITCODE)
	{
		throw "PnPUtil $args failed ($LASTEXITCODE)."
	}
}

function get_devices {
	$devices = @(Get-PnpDevice -PresentOnly | Where-Object { $_.HardwareID -match '^(root\\FakerInput|HID\\FakerInput&Col0[45])$' })
	$active = @{}
	foreach ($name in $components.Keys)
	{
		$found = @($devices | Where-Object { $_.HardwareID -contains $components[$name] })
		if ($found.Count -gt 1)
		{
			throw "Multiple devices match $name."
		}
		if ($found.Count)
		{
			$active[$name] = $found[0]
		}
	}
	return $active
}

function verify_driver($directory) {
	$active = get_devices
	$published = @{}
	foreach ($name in $components.Keys)
	{
		$device = $active[$name]
		if (!$device -or $device.Status -ne 'OK')
		{
			throw "$name is missing or not running."
		}
		$inf = ($device | Get-PnpDeviceProperty -KeyName DEVPKEY_Device_DriverInfPath).Data
		$installed = "$env:windir\System32\drivers\UMDF\$name.dll"
		if ($inf -notmatch '^oem\d+\.inf$' -or
			(Get-FileHash -LiteralPath "$env:windir\INF\$inf").Hash -ne (Get-FileHash -LiteralPath "$directory\driver\$name.inf").Hash -or
			(Get-FileHash -LiteralPath $installed).Hash -ne (Get-FileHash -LiteralPath "$directory\driver\$name.dll").Hash)
		{
			throw "$name differs from the selected driver package."
		}
		$published[$name] = $inf
	}
	return $published
}

function verify_client($directory) {
	$client = "$directory\client\FakerInputClient.dll"
	if ((Get-FileHash -LiteralPath $client).Hash -ne (Get-Content -LiteralPath "$directory\client.sha256"))
	{
		throw "Client DLL verification failed for $client"
	}
}

function discard_version($directory, [switch]$detach) {
	if (!(Test-Path -LiteralPath $directory))
	{
		return
	}
	$resolved = (Get-Item -LiteralPath $directory).FullName
	if ($resolved -notin @($current, $previous, $stage) -or (Get-Item -LiteralPath $directory).LinkType)
	{
		throw "Unexpected setup directory $resolved"
	}
	# Match the exact signed catalog, including any INF staged before an unsuccessful bind.
	$owned = @{}
	if (Test-Path -LiteralPath "$directory\publisher.cer")
	{
		$catalog = (Get-FileHash -LiteralPath "$directory\driver\FakerInput.cat").Hash
		foreach ($package in Get-WindowsDriver -Online)
		{
			$name = [IO.Path]::GetFileNameWithoutExtension($package.OriginalFileName)
			if (!$components.Contains($name))
			{
				continue
			}
			$stored = Join-Path (Split-Path $package.OriginalFileName) 'FakerInput.cat'
			if ((Get-FileHash -LiteralPath $stored).Hash -eq $catalog)
			{
				$owned[$name] = $package.Driver
			}
		}
	}
	if ($detach)
	{
		$bound = get_devices
		if ($bound.FakerInput)
		{
			$children = @(Get-PnpDevice -PresentOnly | Where-Object { $_.HardwareID -match '^HID\\FakerInput&Col0[1-6]$' })
			# Windows protects active keyboards. Unbind our root before removing its children.
			if ($owned.FakerInput)
			{
				invoke_pnp /delete-driver $owned.FakerInput /uninstall
				$owned.Remove('FakerInput')
			}
			$remaining = Get-PnpDevice | Where-Object { $_.InstanceId -in $children.InstanceId }
			foreach ($child in $remaining)
			{
				invoke_pnp /remove-device $child.InstanceId
			}
			invoke_pnp /remove-device $bound.FakerInput.InstanceId
		}
		if ((get_devices).Count)
		{
			throw 'A FakerInput device is still present.'
		}
	}
	foreach ($inf in $owned.Values)
	{
		invoke_pnp /delete-driver $inf
	}
	if (Test-Path -LiteralPath "$directory\publisher.cer")
	{
		$cert = [Security.Cryptography.X509Certificates.X509Certificate2]::new("$directory\publisher.cer")
		foreach ($store in 'TrustedPublisher','Root')
		{
			$entry = "Cert:\LocalMachine\$store\$($cert.Thumbprint)"
			if (Test-Path -LiteralPath $entry)
			{
				Remove-Item -LiteralPath $entry
			}
		}
	}
	Remove-Item -LiteralPath $resolved -Recurse -Force
}

$active = get_devices
if ($action -eq 'status')
{
	if (!$active.Count -and !(Test-Path -LiteralPath $current))
	{
		Write-Output 'FakerInput is not installed.'
		exit 0
	}
	if (!(Test-Path -LiteralPath $current))
	{
		Write-Output 'A pre-existing FakerInput installation is present. No client bundle is active.'
		exit 0
	}
	$published = verify_driver $current
	foreach ($name in $components.Keys)
	{
		$version = (Get-Item -LiteralPath "$current\driver\$name.dll").VersionInfo.FileVersion
		Write-Output "$name $version ($($published[$name])) OK"
	}
	if ((Get-AuthenticodeSignature -LiteralPath "$current\driver\FakerInput.cat").Status -ne 'Valid')
	{
		throw 'The local catalog signature is not valid.'
	}
	$client = "$current\client\FakerInputClient.dll"
	verify_client $current
	$client_version = (Get-Item -LiteralPath $client).VersionInfo.FileVersion
	Write-Output "Client $client_version OK at $client"
	Write-Output "Previous version saved = $(Test-Path -LiteralPath $previous)"
	exit 0
}

if ((Test-Path -LiteralPath $root) -and
	((Get-Item -LiteralPath $root).LinkType -or !(Test-Path -LiteralPath "$root\managed.txt")))
{
	throw "The target directory does not belong to this installer: $root"
}
if (Test-Path -LiteralPath "$current\client\FakerInputClient.dll")
{
	try
	{
		[IO.File]::Open("$current\client\FakerInputClient.dll", 'Open', 'ReadWrite', 'None').Dispose()
	}
	catch [IO.IOException]
	{
		throw 'Close programs using the installed FakerInputClient.dll before changing the installation.'
	}
}
if ($action -eq 'uninstall')
{
	if (!(Test-Path -LiteralPath $current))
	{
		if ($active.Count)
		{
			throw 'Unmanaged driver detected. This uninstaller only removes the installed bundle.'
		}
		Write-Output 'FakerInput is not installed.'
		exit 0
	}
	$null = verify_driver $current
	discard_version $current -detach
	discard_version $previous
	Remove-Item -LiteralPath "$root\managed.txt"
	Remove-Item -LiteralPath $root
	Write-Output 'FakerInput uninstalled.'
	exit 0
}

$old = @{}
if (Test-Path -LiteralPath $current)
{
	$old = verify_driver $current
}
if ($action -eq 'rollback')
{
	if (!(Test-Path -LiteralPath "$previous\driver\FakerInput.cat"))
	{
		throw 'No previous installation is saved. Use uninstall to remove a first installation.'
	}
	$target = $previous
	if (Test-Path -LiteralPath "$target\client.sha256")
	{
		verify_client $target
	}
}
else
{
	$hashes = Get-Content -LiteralPath "$PSScriptRoot\SHA256.json" -Raw | ConvertFrom-Json
	foreach ($item in $hashes.PSObject.Properties)
	{
		if ((Get-FileHash -LiteralPath (Join-Path $PSScriptRoot $item.Name)).Hash -ne $item.Value)
		{
			throw "Bundle file verification failed for $($item.Name)"
		}
	}
	if ($old.Count -and
		(Get-FileHash -LiteralPath "$current\client\FakerInputClient.dll").Hash -eq $hashes.'client\FakerInputClient.dll' -and
		(Get-Content -LiteralPath "$current\bundle.sha256") -eq (Get-FileHash -LiteralPath "$PSScriptRoot\SHA256.json").Hash)
	{
		Write-Output 'This bundle is already installed. Previous version retained.'
		exit 0
	}
	if ($active.Count -and $active.Count -ne 3)
	{
		throw 'Existing installation is not the three-component FakerInput UMDF build.'
	}
	New-Item -ItemType Directory -Path $root -Force | Out-Null
	'FakerInput Local' | Set-Content -LiteralPath "$root\managed.txt" -Encoding ascii
	if (!$old.Count -and $active.Count)
	{
		# Import the package that was actually bound before this tool managed it.
		New-Item -ItemType Directory -Path "$stage\driver" | Out-Null
		try
		{
			foreach ($name in $components.Keys)
			{
				$inf = ($active[$name] | Get-PnpDeviceProperty -KeyName DEVPKEY_Device_DriverInfPath).Data
				if ($inf -notmatch '^oem\d+\.inf$')
				{
					throw "Cannot back up $name ($inf)."
				}
				invoke_pnp /export-driver $inf "$stage\driver"
			}
			$old = verify_driver $stage
			Rename-Item -LiteralPath $stage -NewName 'current'
		}
		catch
		{
			discard_version $stage
			Remove-Item -LiteralPath "$root\managed.txt"
			Remove-Item -LiteralPath $root
			throw
		}
	}
	$target = $stage
	New-Item -ItemType Directory -Path $stage | Out-Null
}
$binding = if ($active.Count) { 'update' } else { 'create' }
$binding_started = $false
try
{
	if ($action -eq 'install')
	{
		Copy-Item -LiteralPath "$PSScriptRoot\driver", "$PSScriptRoot\client" -Destination $stage -Recurse
		$hashes.'client\FakerInputClient.dll' | Set-Content -LiteralPath "$stage\client.sha256" -Encoding ascii
		verify_client $stage
		(Get-FileHash -LiteralPath "$PSScriptRoot\SHA256.json").Hash | Set-Content -LiteralPath "$stage\bundle.sha256" -Encoding ascii
		$cert = New-SelfSignedCertificate -Type CodeSigningCert -Subject 'CN=FakerInput Local Device' -CertStoreLocation Cert:\LocalMachine\My -KeyExportPolicy NonExportable -HashAlgorithm SHA256 -KeyAlgorithm RSA -KeyLength 2048 -NotAfter (Get-Date).AddYears(3)
		try
		{
			Export-Certificate -Cert $cert -FilePath "$stage\publisher.cer" | Out-Null
			Import-Certificate -FilePath "$stage\publisher.cer" -CertStoreLocation Cert:\LocalMachine\Root | Out-Null
			Import-Certificate -FilePath "$stage\publisher.cer" -CertStoreLocation Cert:\LocalMachine\TrustedPublisher | Out-Null
			$signature = Set-AuthenticodeSignature -FilePath "$stage\driver\FakerInput.cat" -Certificate $cert -HashAlgorithm SHA256
			if ($signature.Status -ne 'Valid')
			{
				throw "Catalog signature failed ($($signature.Status))."
			}
		}
		finally
		{
			Remove-Item -LiteralPath "Cert:\LocalMachine\My\$($cert.Thumbprint)" -DeleteKey
		}
	}
	elseif ((Get-AuthenticodeSignature -LiteralPath "$target\driver\FakerInput.cat").Status -ne 'Valid')
	{
		throw 'Saved driver catalog signature is invalid.'
	}
	$binding_started = $true
	& "$PSScriptRoot\bind_driver.exe" $binding "$target\driver"
	if ($LASTEXITCODE -eq 3010)
	{
		throw 'Windows requested a restart. This installation is not verified.'
	}
	if ($LASTEXITCODE)
	{
		throw "Driver setup failed ($LASTEXITCODE)."
	}
	$published = verify_driver $target
}
catch
{
	$failure = $_
	if ($binding_started -and $old.Count)
	{
		& "$PSScriptRoot\bind_driver.exe" update "$current\driver"
		if ($LASTEXITCODE)
		{
			throw "Setup and recovery both failed. Saved packages retained in $root. $failure"
		}
		$null = verify_driver $current
		Write-Output 'Restored the original driver after setup failed.'
	}
	if ($action -eq 'install')
	{
		discard_version $stage -detach:($binding_started -and !$old.Count)
		if (!(Test-Path -LiteralPath "$current\client"))
		{
			discard_version $current
			Remove-Item -LiteralPath "$root\managed.txt"
			Remove-Item -LiteralPath $root
		}
	}
	throw $failure
}
if ($action -eq 'install' -and $old.Count -and (Test-Path -LiteralPath "$current\publisher.cer"))
{
	foreach ($inf in $old.Values)
	{
		if ($inf -notin $published.Values)
		{
			invoke_pnp /delete-driver $inf
		}
	}
}
if ($action -eq 'install')
{
	discard_version $previous
	if ($old.Count)
	{
		Rename-Item -LiteralPath $current -NewName 'previous'
	}
	Rename-Item -LiteralPath $stage -NewName 'current'
	Write-Output "FakerInput installed in $current"
}
else
{
	discard_version $current
	if (Test-Path -LiteralPath "$previous\client")
	{
		Rename-Item -LiteralPath $previous -NewName 'current'
	}
	else
	{
		discard_version $previous
		Remove-Item -LiteralPath "$root\managed.txt"
		Remove-Item -LiteralPath $root
	}
	Write-Output 'Restored the previous FakerInput installation.'
}
