# Downloads MilkDrop3's release from milkdrop2077/MilkDrop3 and puts the presets the MilkDrop3 plugin
# plays, with the textures they use and the release's license, into third_party/milkdrop3, replacing
# whatever is there. The release is a program with a zip archive inside, which 7-Zip opens without
# running it.
$ErrorActionPreference = 'Stop'

$url = 'https://github.com/milkdrop2077/MilkDrop3/releases/download/MilkDrop3/MilkDrop3.exe'
$sha256 = 'E155CA7E600ACBB59E91C6CA55A3BCF2C8C7358CEAD808429ECB8D158BD888D5'

$root = Split-Path -Parent $PSScriptRoot
$dest = Join-Path $root 'third_party\milkdrop3'

$sevenZip = (Get-Command 7z.exe -ErrorAction SilentlyContinue).Source
if (-not $sevenZip -and (Test-Path "$env:ProgramFiles\7-Zip\7z.exe")) {
	$sevenZip = "$env:ProgramFiles\7-Zip\7z.exe"
}
if (-not $sevenZip) {
	throw '7-Zip is needed to unpack the release. Install it from https://www.7-zip.org and run this again.'
}

# Whether the public MilkDrop3 engine the plugin is built from plays the preset as MilkDrop3 does. The
# release also has presets for features only its own program has: double presets (.milk2), its own
# preset format, shader model 4 shaders, waveforms past the 8 of MilkDrop 2, more than 4 custom waves
# or shapes, q33 to q64, get_fft() and the mouse.
#
# A few shaders only compile with Direct3D 9's compiler, which let a variable start from a global of
# the same name. The plugin compiles shaders for Direct3D 11.
$needsDirect3D9Compiler = @(
	'Altunenes - MilkDrop2077 - Information Process3.milk'
	'martin - crystal palace.milk'
	'XorDev - MilkDrop2077 - Grok2.milk'
)

function Test-Playable([string]$path, [string[]]$textures) {
	if ($needsDirect3D9Compiler -contains (Split-Path -Leaf $path)) { return $false }
	$text = [IO.File]::ReadAllText($path)
	if ($text.StartsWith('MD3')) { return $false }
	foreach ($m in [regex]::Matches($text, '(?m)^PSVERSION(?:_WARP|_COMP)?=(\d+)')) {
		if ([int]$m.Groups[1].Value -gt 4) { return $false }
	}
	$wave = [regex]::Match($text, '(?m)^nWaveMode=(\d+)')
	if ($wave.Success -and [int]$wave.Groups[1].Value -ge 8) { return $false }
	if ($text -match '(?m)^(?:wavecode|shapecode)_(?:[4-9]|1[0-5])_enabled=1') { return $false }
	if ($text -match '\bq(?:3[3-9]|[45][0-9]|6[0-4])\b') { return $false }
	if ($text -match '(?i)get_fft|\bmouse|only with MD3') { return $false }

	# Each texture a shader samples by name is in the textures folder
	foreach ($m in [regex]::Matches($text, '\bsampler_(?:[fpFP][cwCW]_)?([A-Za-z0-9_]+)')) {
		$name = $m.Groups[1].Value.ToLowerInvariant()
		if ($name -match '^(main|blur[123]|noise_(lq|lq_lite|mq|hq)|noisevol_(lq|hq)|rand\d\d.*)$') { continue }
		if ($textures -notcontains $name) { return $false }
	}
	return $true
}

# Download and extract in a fresh temporary folder
$work = Join-Path ([IO.Path]::GetTempPath()) ("tmp_milkdrop3_" + [guid]::NewGuid().ToString('N'))
New-Item -ItemType Directory $work | Out-Null
try {
	$exe = Join-Path $work 'MilkDrop3.exe'
	Write-Host "Downloading $url"
	Invoke-WebRequest $url -OutFile $exe
	$hash = (Get-FileHash $exe -Algorithm SHA256).Hash
	if ($hash -ne $sha256) {
		throw "The download's SHA-256 is $hash instead of $sha256"
	}
	& $sevenZip x $exe "-o$(Join-Path $work 'x')" -y 'Milkdrop3\presets\*' 'Milkdrop3\textures\*' 'LICENSE.txt' | Out-Null
	if ($LASTEXITCODE -ne 0) {
		throw "7-Zip couldn't unpack the release"
	}
	$release = Join-Path $work 'x\Milkdrop3'

	$staged = Join-Path $work 'milkdrop3'
	New-Item -ItemType Directory (Join-Path $staged 'presets') | Out-Null
	Copy-Item -Recurse (Join-Path $release 'textures') (Join-Path $staged 'textures')
	Copy-Item (Join-Path $work 'x\LICENSE.txt') (Join-Path $staged 'LICENSE.txt')
	$textures = Get-ChildItem (Join-Path $staged 'textures') -File | ForEach-Object { $_.BaseName.ToLowerInvariant() }

	$kept = 0
	$all = Get-ChildItem (Join-Path $release 'presets') -File
	foreach ($preset in $all) {
		if ($preset.Extension -eq '.milk' -and (Test-Playable $preset.FullName $textures)) {
			Copy-Item -LiteralPath $preset.FullName (Join-Path $staged 'presets')
			$kept++
		}
	}

	if (Test-Path $dest) {
		Remove-Item -Recurse -Force $dest
	}
	New-Item -ItemType Directory -Force (Split-Path -Parent $dest) | Out-Null
	Move-Item $staged $dest
} finally {
	Remove-Item -Recurse -Force $work
}
Write-Host "$kept of $($all.Count) presets are in $dest"
