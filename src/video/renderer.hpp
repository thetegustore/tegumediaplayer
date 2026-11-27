#pragma once

#include "ffmpeg/ffmpeg.hpp"
#include "util/pixel_image.hpp"
#include "video/chroma_siting.hpp"
#include "video/display_color.hpp"

#include <array>
#include <cstdint>
#include <functional>

#include <windows.h>
#include <d3d11.h>
#include <dxgi1_6.h>
#include <wrl/client.h>

namespace tegu {

// Shows video frames in a window with Direct3D 11, scaled to fit with black bars.
//
// Each frame is converted once to the colors the window shows, into an image with mipmaps. Drawing
// scales that image: down through the mipmaps, and up with the filter the options choose. HDR video
// shows in HDR on a monitor with HDR turned on, unless the options turn HDR off, and is tone mapped
// to SDR on others. The renderer keeps the last uploaded frame, as a copy of its own or as the
// plugin's texture, so it can redraw and convert it again without the decoder's frame. All calls
// come from one thread.
class renderer {
public:
	renderer();
	~renderer();

	renderer(const renderer&) = delete;
	renderer& operator=(const renderer&) = delete;

	bool create(HWND window);

	// The device decoders share to decode on the GPU.
	ID3D11Device* device() const { return m_device.Get(); }

	// Whether the device stopped working, such as after a driver update or a GPU reset. A lost
	// renderer draws nothing, and only a new renderer shows video again.
	bool lost() const;

	// Takes the frame. Rotation is in clockwise quarter turns. A frame of AV_PIX_FMT_D3D11 without a
	// hardware frames context holds a texture of this device in data[0], which the renderer reads
	// as it is and keeps, along with the frame's lock on it, until the next upload or clear().
	void upload(const AVFrame* frame, int rotation);

	// The colors and the chroma siting of the last uploaded frame
	const color_description& frame_color() const { return m_source.color; }
	const chroma_transform& frame_chroma() const { return m_source.chroma; }

	// Forgets the frame, so the window shows black.
	void clear();

	// Matches the swap chain to the window's client size and to the monitor the window is on.
	void window_changed();

	// The next draw follows the options. The frame shown is converted again when its colors change.
	void set_options(const video_options& options);

	// Waits until the swap chain can take another frame without blocking.
	void wait_ready();

	void draw();

	// Writes the current frame to a PNG file at its display size, in SDR. Returns false without a
	// frame or when the file can't be written.
	bool save_frame(const wchar_t* path);

	// Writes what the window shows to a PNG file at the window's size, in SDR.
	bool save_view(const wchar_t* path);

	// A picture shown in the middle of the window while there is no frame
	void set_picture(const pixel_image& picture);
	void show_picture(bool show);

private:
	enum class layout { none, semiplanar, planar, rgb };

	struct plane {
		Microsoft::WRL::ComPtr<ID3D11Texture2D> texture;
		Microsoft::WRL::ComPtr<ID3D11ShaderResourceView> view;
		DXGI_FORMAT format = DXGI_FORMAT_UNKNOWN;
		UINT width = 0;
		UINT height = 0;
	};

	// A frame converted for an output, with mipmaps
	struct image {
		Microsoft::WRL::ComPtr<ID3D11Texture2D> texture;
		Microsoft::WRL::ComPtr<ID3D11RenderTargetView> target; // the full-size level
		Microsoft::WRL::ComPtr<ID3D11ShaderResourceView> view; // every level
		UINT width = 0;
		UINT height = 0;
	};

	// The last uploaded frame: where its samples are and how to read them
	struct source {
		layout lay = layout::none;
		bool hw = false;
		bool shared = false; // with hw, the views are of the plugin's texture
		int width = 0;
		int height = 0;
		AVRational sample_aspect = {1, 1};
		int rotation = 0;
		std::array<float, 12> yuv = {}; // YCbCr to R'G'B'
		std::array<float, 2> uv_scale = {1, 1}; // the part of the luma texture the frame covers
		chroma_transform chroma;
		color_description color;
	};

	// Setup and drawing, in renderer.cpp
	bool has_frame() const;
	void display_size(double& width, double& height) const;
	void resize_swap_chain();
	void create_target();
	void draw_view(ID3D11RenderTargetView* target, UINT width, UINT height, const image& frame);
	void draw_frame(ID3D11RenderTargetView* target, const D3D11_VIEWPORT& viewport, const image& frame);
	void draw_quad(ID3D11RenderTargetView* target, const D3D11_VIEWPORT& viewport, ID3D11PixelShader* ps, ID3D11Buffer* ps_params, ID3D11ShaderResourceView* const (&views)[3], std::array<float, 2> uv_scale, int rotation);
	bool save_image(const wchar_t* path, UINT width, UINT height, const std::function<void(ID3D11RenderTargetView*, const image&)>& draw_into);
	bool ensure_plane(plane& p, DXGI_FORMAT format, UINT width, UINT height);
	void write_plane(plane& p, const uint8_t* data, int linesize, UINT row_bytes);

	// Uploading and converting, in renderer_convert.cpp
	bool upload_hw(const AVFrame* frame);
	bool upload_shared(const AVFrame* frame);
	bool upload_sw(const AVFrame* frame);
	void set_hw_views(DXGI_FORMAT luma, DXGI_FORMAT chroma);
	bool ensure_image(image& img, UINT width, UINT height);
	bool convert(image& out, const display_output& output);

	// The monitor and the swap chain's colors, in renderer_output.cpp
	void refresh_display();
	bool apply_output();

	HWND m_window = nullptr;
	video_options m_options;
	Microsoft::WRL::ComPtr<ID3D11Device> m_device;
	Microsoft::WRL::ComPtr<ID3D11DeviceContext> m_context;
	Microsoft::WRL::ComPtr<IDXGISwapChain3> m_swap_chain;
	Microsoft::WRL::ComPtr<ID3D11RenderTargetView> m_target;
	HANDLE m_frame_waitable = nullptr;
	UINT m_target_width = 0;
	UINT m_target_height = 0;

	Microsoft::WRL::ComPtr<ID3D11VertexShader> m_vs;
	Microsoft::WRL::ComPtr<ID3D11PixelShader> m_ps_convert_semiplanar;
	Microsoft::WRL::ComPtr<ID3D11PixelShader> m_ps_convert_planar;
	Microsoft::WRL::ComPtr<ID3D11PixelShader> m_ps_convert_rgb;
	Microsoft::WRL::ComPtr<ID3D11PixelShader> m_ps_scale;
	Microsoft::WRL::ComPtr<ID3D11PixelShader> m_ps_picture;
	Microsoft::WRL::ComPtr<ID3D11SamplerState> m_sampler;
	Microsoft::WRL::ComPtr<ID3D11Buffer> m_quad_params;
	Microsoft::WRL::ComPtr<ID3D11Buffer> m_convert_params;
	Microsoft::WRL::ComPtr<ID3D11Buffer> m_scale_params;

	// The current frame's samples, as planes of a software frame or as a copy of a decoder surface,
	// and the frame converted for the window
	source m_source;
	plane m_planes[3];
	Microsoft::WRL::ComPtr<ID3D11Texture2D> m_hw_texture;
	Microsoft::WRL::ComPtr<ID3D11ShaderResourceView> m_hw_views[2];

	// The frame of a plugin's texture, and the views of that texture, while it is the current frame
	av::frame_ptr m_shared_frame{av_frame_alloc()};
	Microsoft::WRL::ComPtr<ID3D11ShaderResourceView> m_shared_views[2];
	DXGI_FORMAT m_image_format = DXGI_FORMAT_B8G8R8A8_UNORM;
	image m_image;

	// The monitor showing most of the window, and what the swap chain shows
	Microsoft::WRL::ComPtr<IDXGIFactory1> m_display_factory;
	bool m_display_hdr = false;
	double m_display_peak = 0;
	bool m_hdr_possible = false; // ten-bit swap chain and images
	display_output m_output;

	plane m_picture;
	bool m_picture_visible = false;

	// Software frames in formats the shaders don't read get converted first
	av::sws_ptr m_sws;
	av::frame_ptr m_converted;
};

}
