# Makes the test files with loop points in tests/media: a stereo sweep of 0.6 s at 48 kHz, which
# loops from sample 9000 to the sample before 21000, as Ogg Vorbis, Opus and FLAC files with
# LOOPSTART and LOOPLENGTH tags, a FLAC file whose loop ends at the file's end, a WAV file with a smpl
# chunk, and an ADX file with a version 3 loop header.
#
#   py tools/make_loop_media.py <ffmpeg.exe> <output folder>

import os
import struct
import subprocess
import sys

RATE = 48000
SECONDS = 0.6
LOOP_START = 9000
LOOP_END = 21000  # the first sample after the loop
SOURCE = f"aevalsrc=0.5*sin(2*PI*(200+500*t)*t)|0.5*sin(2*PI*(300+400*t)*t):s={RATE}:d={SECONDS}"


def encode(ffmpeg, output, codec, *extra):
	subprocess.run([ffmpeg, "-hide_banner", "-loglevel", "error", "-y", "-f", "lavfi", "-i", SOURCE, "-c:a", codec, *extra, output], check=True)


def tags(end_tag, end_value):
	return ["-metadata", f"LOOPSTART={LOOP_START}", "-metadata", f"{end_tag}={end_value}"]


def add_smpl_chunk(path):
	with open(path, "rb") as f:
		data = bytearray(f.read())
	# The smpl chunk's loop end is the last sample the loop plays
	header = struct.pack("<9I", 0, 0, 1000000000 // RATE, 60, 0, 0, 0, 1, 0)
	loop = struct.pack("<6I", 0, 0, LOOP_START, LOOP_END - 1, 0, 0)
	body = header + loop
	data += b"smpl" + struct.pack("<I", len(body)) + body
	data[4:8] = struct.pack("<I", len(data) - 8)
	with open(path, "wb") as f:
		f.write(data)


def add_adx_loop(path):
	with open(path, "rb") as f:
		original = f.read()
	copyright_offset = struct.unpack(">H", original[2:4])[0]
	audio = original[copyright_offset + 4:]
	channels = original[0x08]

	# A version 3 header with its loop fields, then "(c)CRI" right before the audio
	new_offset = 0x2E
	header = bytearray(original[:0x14])
	header[2:4] = struct.pack(">H", new_offset)
	header[0x12] = 3
	header[0x13] = 0
	data_start = new_offset + 4
	start_byte = data_start + LOOP_START // 32 * 18 * channels
	end_byte = data_start + (LOOP_END + 31) // 32 * 18 * channels
	header += struct.pack(">HH", 0, 1)
	header += struct.pack(">IIIII", 1, LOOP_START, start_byte, LOOP_END, end_byte)
	header += b"(c)CRI"
	assert len(header) == data_start
	with open(path, "wb") as f:
		f.write(bytes(header) + audio)


def main():
	ffmpeg, folder = sys.argv[1], sys.argv[2]
	length = LOOP_END - LOOP_START
	encode(ffmpeg, os.path.join(folder, "loop.ogg"), "libvorbis", *tags("LOOPLENGTH", length))
	encode(ffmpeg, os.path.join(folder, "loop.opus"), "libopus", "-b:a", "128k", *tags("LOOPLENGTH", length))
	encode(ffmpeg, os.path.join(folder, "loop.flac"), "flac", *tags("LOOPLENGTH", length))
	encode(ffmpeg, os.path.join(folder, "loop_to_end.flac"), "flac", *tags("LOOPEND", int(RATE * SECONDS)))
	wav = os.path.join(folder, "loop.wav")
	encode(ffmpeg, wav, "pcm_s16le")
	add_smpl_chunk(wav)
	adx = os.path.join(folder, "loop.adx")
	encode(ffmpeg, adx, "adpcm_adx")
	add_adx_loop(adx)


main()
