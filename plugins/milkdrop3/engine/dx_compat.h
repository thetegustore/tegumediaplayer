// The Direct3D 11 objects that stand in for the Direct3D 9 and D3DX ones MilkDrop's code was written
// for, under the names the engine uses for them.

#ifndef MILKDROP3_DX_COMPAT_H
#define MILKDROP3_DX_COMPAT_H 1

#include <windows.h>
#include <d3d9types.h>
#include <DirectXMath.h>

#include "dx9on11/constant_table.hpp"
#include "dx9on11/device.hpp"
#include "dx9on11/shader.hpp"
#include "dx9on11/texture.hpp"

typedef dx9on11::device dx_device;
typedef dx9on11::texture dx_texture;
typedef dx9on11::shader dx_shader;
typedef dx9on11::constant_table dx_constant_table;
typedef const dx9on11::constant* dx_constant_handle;

using DirectX::XMFLOAT3;
using DirectX::XMFLOAT4;
using DirectX::XMMATRIX;

#endif
