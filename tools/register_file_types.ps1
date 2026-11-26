# Registers Tegu Media Player with Windows as an app that opens media files.
#
# Windows lets only the user pick default apps, so registering makes Tegu Media Player one of the
# choices in Open with and in Settings. Settings under Default apps lists only apps registered for
# all users, which -AllUsers does from an elevated PowerShell. With -ReplaceVlc, file types that
# open in VLC through the machine-wide default open in Tegu Media Player instead, for the current
# user. File types where the user picked VLC themselves are listed at the end, to pick again in
# Settings.
#
#   tools\register_file_types.ps1 [-Exe <path>] [-AllUsers] [-ReplaceVlc]
#   tools\register_file_types.ps1 [-AllUsers] -Unregister
param(
	[string]$Exe = (Join-Path (Split-Path -Parent $PSScriptRoot) 'dist\tegumediaplayer.exe'),
	[switch]$AllUsers,
	[switch]$ReplaceVlc,
	[switch]$Unregister
)
$ErrorActionPreference = 'Stop'

if ($AllUsers -and -not ([Security.Principal.WindowsPrincipal][Security.Principal.WindowsIdentity]::GetCurrent()).IsInRole([Security.Principal.WindowsBuiltInRole]::Administrator)) {
	throw '-AllUsers needs an elevated PowerShell'
}

$appName = 'Tegu Media Player'
# The player gets a Start menu shortcut, as installed apps have
$shortcut = Join-Path ([Environment]::GetFolderPath($(if ($AllUsers) { 'CommonPrograms' } else { 'Programs' }))) "$appName.lnk"
$clientPath = 'Software\Clients\Media\TeguMediaPlayer'
$capabilitiesPath = "$clientPath\Capabilities"
$progIds = @{
	audio = 'TeguMediaPlayer.Audio'
	video = 'TeguMediaPlayer.Video'
	playlist = 'TeguMediaPlayer.Playlist'
}
$typeNames = @{
	audio = 'Audio file'
	video = 'Video file'
	playlist = 'Playlist'
}

# The file types the player opens, which res/media_types.json lists for the player too. The media
# types come from VLC's list of those FFmpeg plays. Archives, disc images, MIDI and DRM-protected
# files are left out.
$mediaTypes = Get-Content (Join-Path (Split-Path -Parent $PSScriptRoot) 'res\media_types.json') -Raw | ConvertFrom-Json
$extensions = @{}
foreach ($kind in $progIds.Keys) {
	$extensions[$kind] = $mediaTypes.$kind | ForEach-Object { ".$_" }
}

# The registration goes to the registry of all users or of the current one. Taking over the VLC
# defaults and reading the user's choices always concern the current user.
$user = [Microsoft.Win32.Registry]::CurrentUser
$root = if ($AllUsers) { [Microsoft.Win32.Registry]::LocalMachine } else { $user }
$classes = 'Software\Classes'
$fileExts = 'Software\Microsoft\Windows\CurrentVersion\Explorer\FileExts'

# Opens a registration key for writing, creating it when missing, without touching what it
# already holds
function Open-WritableKey([string]$path) {
	return $root.CreateSubKey($path)
}

function Get-UserChoice([string]$ext) {
	$key = $user.OpenSubKey("$fileExts\$ext\UserChoice")
	if (-not $key) {
		return $null
	}
	try {
		return $key.GetValue('ProgId')
	} finally {
		$key.Dispose()
	}
}

# The ProgID a type opens with when the user made no choice, from the merged HKCR view
function Get-ClassDefault([string]$ext) {
	$key = [Microsoft.Win32.Registry]::ClassesRoot.OpenSubKey($ext)
	if (-not $key) {
		return $null
	}
	try {
		return $key.GetValue('')
	} finally {
		$key.Dispose()
	}
}

if ($Unregister) {
	foreach ($kind in $progIds.Keys) {
		$progId = $progIds[$kind]
		foreach ($ext in $extensions[$kind]) {
			if (-not $AllUsers) {
				$key = $user.OpenSubKey("$classes\$ext", $true)
				if ($key) {
					# Types this script took over go back to the machine-wide default
					if ($key.GetValue('') -eq $progId) {
						$key.DeleteValue('')
					}
					$key.Dispose()
				}
			}
			$openWith = $root.OpenSubKey("$classes\$ext\OpenWithProgids", $true)
			if ($openWith) {
				$openWith.DeleteValue($progId, $false)
				$openWith.Dispose()
			}
		}
		$root.DeleteSubKeyTree("$classes\$progId", $false)
	}
	$root.DeleteSubKeyTree("$classes\Applications\tegumediaplayer.exe", $false)
	$root.DeleteSubKeyTree($clientPath, $false)
	$registered = $root.OpenSubKey('Software\RegisteredApplications', $true)
	if ($registered) {
		$registered.DeleteValue($appName, $false)
		$registered.Dispose()
	}
	if (Test-Path $shortcut) {
		Remove-Item $shortcut
	}
} else {
	$Exe = (Resolve-Path $Exe).Path
	$command = "`"$Exe`" `"%1`""
	# Icon locations take no quotes, even around paths with spaces
	$icon = "$Exe,0"

	# The app itself, for Open with
	$app = Open-WritableKey "$classes\Applications\tegumediaplayer.exe"
	$app.SetValue('FriendlyAppName', $appName)
	$app.Dispose()
	$appCommand = Open-WritableKey "$classes\Applications\tegumediaplayer.exe\shell\open\command"
	$appCommand.SetValue('', $command)
	$appCommand.Dispose()

	# Capabilities, which list Tegu Media Player in Settings under Default apps
	$caps = Open-WritableKey $capabilitiesPath
	$caps.SetValue('ApplicationName', $appName)
	$caps.SetValue('ApplicationDescription', 'Plays video and audio files')
	$caps.SetValue('ApplicationIcon', $icon)
	$caps.Dispose()
	# The registered name matches ApplicationName, as the Default Programs documentation asks
	$registered = Open-WritableKey 'Software\RegisteredApplications'
	$registered.SetValue($appName, $capabilitiesPath)
	$registered.Dispose()

	$shell = New-Object -ComObject WScript.Shell
	$link = $shell.CreateShortcut($shortcut)
	$link.TargetPath = $Exe
	$link.WorkingDirectory = Split-Path -Parent $Exe
	$link.IconLocation = $icon
	$link.Description = 'Plays video and audio files'
	$link.Save()

	foreach ($kind in $progIds.Keys) {
		$progId = $progIds[$kind]
		$prog = Open-WritableKey "$classes\$progId"
		$prog.SetValue('', $typeNames[$kind])
		$prog.Dispose()
		$progIcon = Open-WritableKey "$classes\$progId\DefaultIcon"
		$progIcon.SetValue('', $icon)
		$progIcon.Dispose()
		$progCommand = Open-WritableKey "$classes\$progId\shell\open\command"
		$progCommand.SetValue('', $command)
		$progCommand.Dispose()

		$assoc = Open-WritableKey "$capabilitiesPath\FileAssociations"
		$supported = Open-WritableKey "$classes\Applications\tegumediaplayer.exe\SupportedTypes"
		foreach ($ext in $extensions[$kind]) {
			$assoc.SetValue($ext, $progId)
			$supported.SetValue($ext, '')
			$openWith = Open-WritableKey "$classes\$ext\OpenWithProgids"
			$openWith.SetValue($progId, '')
			$openWith.Dispose()

			if ($ReplaceVlc -and -not (Get-UserChoice $ext) -and (Get-ClassDefault $ext) -like 'VLC*') {
				$extKey = $user.CreateSubKey("$classes\$ext")
				$extKey.SetValue('', $progId)
				$extKey.Dispose()
				"now opens in $appName`: $ext"
			}
		}
		$assoc.Dispose()
		$supported.Dispose()
	}
}

# Tell Explorer the associations changed
Add-Type -Namespace Tegu -Name Shell -MemberDefinition '[DllImport("shell32.dll")] public static extern void SHChangeNotify(int eventId, uint flags, System.IntPtr item1, System.IntPtr item2);'
[Tegu.Shell]::SHChangeNotify(0x08000000, 0, [IntPtr]::Zero, [IntPtr]::Zero)

if (-not $Unregister) {
	$picked = $extensions.Values | ForEach-Object { $_ } | Where-Object { (Get-UserChoice $_) -like 'VLC*' } | Sort-Object
	if ($picked) {
		"You picked VLC for these, so they need picking again in Settings: $($picked -join ' ')"
		"Pick them in Settings, under Apps, Default apps, $appName."
	}
}
