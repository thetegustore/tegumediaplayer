#include "util/png_file.hpp"

#include "util/picture_bytes.hpp"

#include <fstream>
#include <iterator>
#include <limits>
#include <vector>

#include <windows.h>
#include <wincodec.h>
#include <wrl/client.h>

using Microsoft::WRL::ComPtr;

namespace tegu {

bool write_png(const wchar_t* path, const uint8_t* bgra, uint32_t width, uint32_t height, uint32_t pitch) {
	ComPtr<IWICImagingFactory> factory;
	ComPtr<IWICStream> stream;
	ComPtr<IWICBitmapEncoder> encoder;
	ComPtr<IWICBitmapFrameEncode> frame;
	if (FAILED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&factory))) ||
		FAILED(factory->CreateStream(&stream)) ||
		FAILED(stream->InitializeFromFilename(path, GENERIC_WRITE)) ||
		FAILED(factory->CreateEncoder(GUID_ContainerFormatPng, nullptr, &encoder)) ||
		FAILED(encoder->Initialize(stream.Get(), WICBitmapEncoderNoCache)) ||
		FAILED(encoder->CreateNewFrame(&frame, nullptr)) ||
		FAILED(frame->Initialize(nullptr)) ||
		FAILED(frame->SetSize(width, height)))
		return false;

	WICPixelFormatGUID format = GUID_WICPixelFormat32bppBGRA;
	if (FAILED(frame->SetPixelFormat(&format)) || format != GUID_WICPixelFormat32bppBGRA)
		return false;
	return SUCCEEDED(frame->WritePixels(height, pitch, pitch * height, const_cast<BYTE*>(bgra))) && SUCCEEDED(frame->Commit()) && SUCCEEDED(encoder->Commit());
}

pixel_image read_png(const wchar_t* path) {
	std::ifstream file(path, std::ios::binary);
	std::vector<uint8_t> bytes{std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>()};
	return decode_picture(bytes, std::numeric_limits<int>::max());
}

}
