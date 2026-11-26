// Following the monitor the window is on, and switching the swap chain between SDR and HDR

#include "video/renderer.hpp"

#include <algorithm>
#include <cmath>

using Microsoft::WRL::ComPtr;

namespace tegu {

namespace {

// For a monitor that doesn't report how bright it gets
constexpr double default_display_peak = 1000;

// Chromaticity in the units of DXGI_HDR_METADATA_HDR10
void set_chromaticity(UINT16 (&out)[2], const AVCIExy& c) {
	out[0] = UINT16(std::lround(av_q2d(c.x) * 50000));
	out[1] = UINT16(std::lround(av_q2d(c.y) * 50000));
}

}

void renderer::refresh_display() {
	// A factory made before a display change, such as HDR being turned on, still reports the old state
	if (!m_display_factory || !m_display_factory->IsCurrent()) {
		m_display_factory.Reset();
		if (FAILED(CreateDXGIFactory1(IID_PPV_ARGS(&m_display_factory))))
			return;
	}

	RECT window;
	GetWindowRect(m_window, &window);
	LONG best_area = -1;
	ComPtr<IDXGIAdapter1> adapter;
	for (UINT a = 0; m_display_factory->EnumAdapters1(a, &adapter) != DXGI_ERROR_NOT_FOUND; a++) {
		ComPtr<IDXGIOutput> output;
		for (UINT o = 0; adapter->EnumOutputs(o, &output) != DXGI_ERROR_NOT_FOUND; o++) {
			ComPtr<IDXGIOutput6> output6;
			DXGI_OUTPUT_DESC1 desc;
			if (FAILED(output.As(&output6)) || FAILED(output6->GetDesc1(&desc)))
				continue;
			RECT overlap;
			LONG area = IntersectRect(&overlap, &window, &desc.DesktopCoordinates) ? (overlap.right - overlap.left) * (overlap.bottom - overlap.top) : 0;
			if (area > best_area) {
				best_area = area;
				m_display_hdr = desc.ColorSpace == DXGI_COLOR_SPACE_RGB_FULL_G2084_NONE_P2020;
				m_display_peak = desc.MaxLuminance;
			}
		}
	}

	if (apply_output() && has_frame() && !convert(m_image, m_output))
		clear();
}

bool renderer::apply_output() {
	display_output wanted;
	wanted.sdr_white = m_options.sdr_white;
	if (m_options.hdr && m_hdr_possible && m_display_hdr && has_frame() && is_hdr(m_source.color.transfer)) {
		UINT support = 0;
		if (SUCCEEDED(m_swap_chain->CheckColorSpaceSupport(DXGI_COLOR_SPACE_RGB_FULL_G2084_NONE_P2020, &support)) && (support & DXGI_SWAP_CHAIN_COLOR_SPACE_SUPPORT_FLAG_PRESENT)) {
			wanted.hdr = true;
			wanted.peak = m_display_peak > 0 ? m_display_peak : default_display_peak;
			wanted.hdr_brightness = m_options.hdr_brightness / 100.0;
		}
	}
	if (wanted == m_output)
		return false;

	m_swap_chain->SetColorSpace1(wanted.hdr ? DXGI_COLOR_SPACE_RGB_FULL_G2084_NONE_P2020 : DXGI_COLOR_SPACE_RGB_FULL_G22_NONE_P709);
	ComPtr<IDXGISwapChain4> swap_chain4;
	if (SUCCEEDED(m_swap_chain.As(&swap_chain4))) {
		if (wanted.hdr) {
			// Tone mapping keeps the output within the display's peak
			const AVColorPrimariesDesc* bt2020 = av_csp_primaries_desc_from_id(AVCOL_PRI_BT2020);
			DXGI_HDR_METADATA_HDR10 metadata = {};
			set_chromaticity(metadata.RedPrimary, bt2020->prim.r);
			set_chromaticity(metadata.GreenPrimary, bt2020->prim.g);
			set_chromaticity(metadata.BluePrimary, bt2020->prim.b);
			set_chromaticity(metadata.WhitePoint, bt2020->wp);
			metadata.MaxMasteringLuminance = UINT(wanted.peak);
			metadata.MaxContentLightLevel = UINT16(std::min(wanted.peak, 65535.0));
			swap_chain4->SetHDRMetaData(DXGI_HDR_METADATA_TYPE_HDR10, sizeof(metadata), &metadata);
		} else {
			swap_chain4->SetHDRMetaData(DXGI_HDR_METADATA_TYPE_NONE, 0, nullptr);
		}
	}
	m_output = wanted;
	return true;
}

}
