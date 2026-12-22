/*
 * d3d11.h - the Direct3D 11 functions reached through LoadLibrary/GetProcAddress.
 * Nothing links against d3d11.lib: the entry points are function pointers in the
 * LibD3D11 singleton, which comes up the first time a window wants a swap chain.
 * The media pane's shader is compiled ahead of time (gpu_shader.hlsl ->
 * gpu_shader_code.h), so no shader compiler module is loaded. doc/gpu.md.
 */
#ifndef APP_DYNLIB_D3D11_H
#define APP_DYNLIB_D3D11_H

#include "../definc.h"

#include <windows.h>
#include <d3d11.h>      /* the types; the functions come from the binding */
#include <stdbool.h>

typedef HRESULT (STDAPICALLTYPE *d3d11_CreateDeviceAndSwapChain)(
    IDXGIAdapter* pAdapter,
    D3D_DRIVER_TYPE DriverType,
    HMODULE Software,
    UINT Flags,
    const D3D_FEATURE_LEVEL* pFeatureLevels,
    UINT FeatureLevels,
    UINT SDKVersion,
    const DXGI_SWAP_CHAIN_DESC* pSwapChainDesc,
    IDXGISwapChain** ppSwapChain,
    ID3D11Device** ppDevice,
    D3D_FEATURE_LEVEL* pFeatureLevel,
    ID3D11DeviceContext** ppImmediateContext);

/* Every Direct3D 11 function the app calls. The handle and the pointers are set
 * together by d3d11_require(). */
typedef struct LibD3D11 {
    HMODULE d3d11;                                           // [1..1] [owned] [const] the module
    d3d11_CreateDeviceAndSwapChain CreateDeviceAndSwapChain; // [1..1] [const]
} LibD3D11;

/* The singleton, brought up on the first call. NULL when the module cannot be
 * loaded or a symbol is missing; the reason is then in the calling thread's
 * last-error slot. Subsequent calls return the same object without loading
 * anything again. */
LibD3D11* d3d11_require(void);   // [lock]

#endif /* APP_DYNLIB_D3D11_H */
