# Makes short test clips with the ffmpeg.exe in third_party/ffmpeg, for the seek benchmark and for
# checking how the player shows video. The clips go into the given folder, build\test_clips by default.
param([string] $Out)
$ErrorActionPreference = 'Stop'

$root = Split-Path -Parent $PSScriptRoot
$ffmpeg = Join-Path $root 'third_party\ffmpeg\bin\ffmpeg.exe'
if (-not $Out) {
	$Out = Join-Path $root 'build\test_clips'
}
New-Item -ItemType Directory -Force $Out | Out-Null

# Arguments go as one array, since PowerShell splits a bare -c:v into two
function Invoke-Ffmpeg([string] $name, [string[]] $arguments) {
	Write-Host "Making $name"
	& $ffmpeg -v error -y @arguments (Join-Path $Out $name)
	if ($LASTEXITCODE -ne 0) {
		throw "ffmpeg failed to make $name"
	}
}

$vp9 = @('-c:v', 'libvpx-vp9', '-deadline', 'realtime', '-cpu-used', '8')

# Ordinary video and audio, and the same with 4:4:4 VP9, which GPUs don't decode
Invoke-Ffmpeg 'normal.mp4' @('-f', 'lavfi', '-i', 'testsrc2=s=1280x720:r=30:d=10', '-f', 'lavfi', '-i', 'sine=frequency=440:d=10', '-c:v', 'libopenh264', '-pix_fmt', 'yuv420p', '-g', '60', '-c:a', 'aac', '-shortest')
Invoke-Ffmpeg 'yuv444.webm' (@('-f', 'lavfi', '-i', 'testsrc2=s=1280x720:r=30:d=10', '-f', 'lavfi', '-i', 'sine=frequency=440:d=10', '-pix_fmt', 'yuv444p', '-g', '60', '-b:v', '2M') + $vp9 + @('-c:a', 'libopus', '-shortest'))
Invoke-Ffmpeg 'audio.m4a' @('-f', 'lavfi', '-i', 'sine=frequency=440:d=10', '-c:a', 'aac')

# Two audio tracks, a sine tagged English and silence tagged Japanese, for switching tracks and for
# the preferred languages
Invoke-Ffmpeg 'tracks.mkv' @('-f', 'lavfi', '-i', 'testsrc2=s=640x360:r=30:d=10', '-f', 'lavfi', '-i', 'sine=frequency=440:d=10', '-f', 'lavfi', '-i', 'anullsrc=r=48000:cl=stereo', '-map', '0', '-map', '1', '-map', '2', '-c:v', 'libopenh264', '-pix_fmt', 'yuv420p', '-c:a', 'aac', '-metadata:s:a:0', 'language=eng', '-metadata:s:a:1', 'language=jpn', '-t', '10')

# Rings that get finer toward the edges of a 4K frame, which alias when scaled down without filtering
Invoke-Ffmpeg 'zoneplate.webm' (@('-f', 'lavfi', '-i', 'color=gray:s=3840x2160:r=30:d=2,format=yuv420p', '-vf', "geq=lum='128+110*sin((pow(X-1920,2)+pow(Y-1080,2))/4000)':cb=128:cr=128", '-b:v', '40M') + $vp9)

# A red square on blue with left-sited 4:2:0 chroma, for where chroma lands at edges
Invoke-Ffmpeg 'edge_left.mkv' @('-f', 'lavfi', '-i', 'color=blue:s=64x64:r=30:d=3', '-vf', 'drawbox=x=24:y=24:w=16:h=16:color=red:t=fill,format=yuv420p', '-c:v', 'ffv1', '-chroma_sample_location', 'left')

# HDR in PQ with BT.2020 primaries. The tags go on the frames, because ffmpeg takes them from there
# over its output options.
$pq = 'setparams=color_primaries=bt2020:color_trc=smpte2084:colorspace=bt2020nc:range=tv'

# Gray bars at the limited-range 10-bit luma codes 458, 723 and 855, which PQ puts at about 56,
# 1000 and 4000 nits. They come lossless in FFV1, which decodes in software, and in VP9, which
# GPUs decode.
$bars = @('-f', 'lavfi', '-i', 'color=black:s=480x270:r=30:d=3,format=yuv420p10le', '-vf', "geq=lum='if(lt(X,W/3),458,if(lt(X,2*W/3),723,855))':cb=512:cr=512,$pq")
Invoke-Ffmpeg 'pq_bars_sw.mkv' ($bars + @('-c:v', 'ffv1'))
Invoke-Ffmpeg 'pq_bars_hw.webm' ($bars + $vp9 + @('-lossless', '1'))

# A moving test pattern whose brightest parts reach thousands of nits, to watch on a monitor
Invoke-Ffmpeg 'pq_pattern.webm' (@('-f', 'lavfi', '-i', 'testsrc2=s=1920x1080:r=30:d=20,format=yuv420p10le', '-vf', "geq=lum='64+876*0.95*pow(lum(X,Y)/1023,1.2)':cb='cb(X,Y)':cr='cr(X,Y)',$pq", '-b:v', '8M', '-profile:v', '2') + $vp9)
