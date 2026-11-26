# Downloads the newest FFmpeg release build (LGPL, shared DLLs, win64) from BtbN/FFmpeg-Builds
# into third_party/ffmpeg, replacing whatever is there.
$ErrorActionPreference = 'Stop'

$root = Split-Path -Parent $PSScriptRoot
$dest = Join-Path $root 'third_party\ffmpeg'

# Pick the highest nX.Y release branch build from the rolling "latest" release
$release = Invoke-RestMethod 'https://api.github.com/repos/BtbN/FFmpeg-Builds/releases/latest'
$asset = $release.assets |
	Where-Object { $_.name -match '^ffmpeg-n(\d+)\.(\d+)-latest-win64-lgpl-shared-[\d.]+\.zip$' } |
	Sort-Object { [version]($_.name -replace '^ffmpeg-n(\d+\.\d+)-.*$', '$1') } |
	Select-Object -Last 1
if (-not $asset) {
	throw 'No win64 LGPL shared release build found in the latest BtbN release'
}
Write-Host "Downloading $($asset.name) ($([math]::Round($asset.size / 1MB)) MB)"

# Download and extract in a fresh temporary folder
$work = Join-Path ([IO.Path]::GetTempPath()) ("tmp_ffmpeg_" + [guid]::NewGuid().ToString('N'))
New-Item -ItemType Directory $work | Out-Null
try {
	$zip = Join-Path $work $asset.name
	Invoke-WebRequest $asset.browser_download_url -OutFile $zip
	Expand-Archive $zip -DestinationPath (Join-Path $work 'x')
	$inner = Get-ChildItem (Join-Path $work 'x') -Directory | Select-Object -First 1
	foreach ($sub in 'bin', 'include', 'lib') {
		if (-not (Test-Path (Join-Path $inner.FullName $sub))) {
			throw "Archive has no $sub folder"
		}
	}

	if (Test-Path $dest) {
		Remove-Item -Recurse -Force $dest
	}
	New-Item -ItemType Directory -Force (Split-Path -Parent $dest) | Out-Null
	Move-Item $inner.FullName $dest
	Set-Content (Join-Path $dest 'BUILD.txt') $asset.name
} finally {
	Remove-Item -Recurse -Force $work
}
Write-Host "FFmpeg is in $dest"
