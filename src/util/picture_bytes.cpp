#include "util/picture_bytes.hpp"

#include <windows.h>
#include <wincodec.h>
#include <wrl/client.h>

#include <algorithm>
#include <cmath>

using Microsoft::WRL::ComPtr;

namespace tegu {

pixel_image decode_picture(std::span<const uint8_t> bytes, int max_size) {
	ComPtr<IWICImagingFactory> factory;
	ComPtr<IWICStream> stream;
	ComPtr<IWICBitmapDecoder> decoder;
	ComPtr<IWICBitmapFrameDecode> frame;
	UINT width = 0, height = 0;
	if (bytes.empty() || max_size <= 0 || FAILED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&factory))) ||
		FAILED(factory->CreateStream(&stream)) ||
		FAILED(stream->InitializeFromMemory(const_cast<BYTE*>(bytes.data()), DWORD(bytes.size()))) ||
		FAILED(factory->CreateDecoderFromStream(stream.Get(), nullptr, WICDecodeMetadataCacheOnDemand, &decoder)) ||
		FAILED(decoder->GetFrame(0, &frame)) ||
		FAILED(frame->GetSize(&width, &height)) || width == 0 || height == 0)
		return {};

	// A picture that fits keeps its pixels as they are
	ComPtr<IWICBitmapSource> source = frame;
	UINT scaled_width = width, scaled_height = height;
	if (std::max(width, height) > UINT(max_size)) {
		double scale = double(max_size) / std::max(width, height);
		scaled_width = std::max(1u, UINT(std::lround(width * scale)));
		scaled_height = std::max(1u, UINT(std::lround(height * scale)));
		ComPtr<IWICBitmapScaler> scaler;
		if (FAILED(factory->CreateBitmapScaler(&scaler)) || FAILED(scaler->Initialize(frame.Get(), scaled_width, scaled_height, WICBitmapInterpolationModeHighQualityCubic)))
			return {};
		source = scaler;
	}
	ComPtr<IWICFormatConverter> converter;
	if (FAILED(factory->CreateFormatConverter(&converter)) ||
		FAILED(converter->Initialize(source.Get(), GUID_WICPixelFormat32bppBGRA, WICBitmapDitherTypeNone, nullptr, 0, WICBitmapPaletteTypeCustom)))
		return {};

	pixel_image image;
	image.pixels.resize(size_t(scaled_width) * scaled_height);
	UINT stride = scaled_width * 4;
	if (FAILED(converter->CopyPixels(nullptr, stride, stride * scaled_height, reinterpret_cast<BYTE*>(image.pixels.data()))))
		return {};
	image.width = int(scaled_width);
	image.height = int(scaled_height);
	return image;
}

}
