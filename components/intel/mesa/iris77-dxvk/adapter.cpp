// SPDX-License-Identifier: MIT
// Diagnostic only. Adapter enumeration and initialization never prove
// rendering.
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <cstdio>
#include <d3d11.h>
#include <d3d9.h>
#include <windows.h>
#include <wrl/client.h>

using Microsoft::WRL::ComPtr;

int main() {
  setbuf(stdout, nullptr);
  std::printf("bits=%zu enumeration only, no frames\n", sizeof(void *) * 8);
  ComPtr<IDirect3D9> api;
  api.Attach(Direct3DCreate9(D3D_SDK_VERSION));
  D3DADAPTER_IDENTIFIER9 legacy{};
  if (!api || api->GetAdapterCount() != 1 ||
      FAILED(api->GetAdapterIdentifier(0, 0, &legacy)))
    return 2;
  std::printf("D3D9 adapter=%04lx:%04lx\n", legacy.VendorId, legacy.DeviceId);
  if (legacy.VendorId != 0x8086 || legacy.DeviceId != 0x0a2e)
    return 3;

  ComPtr<IDXGIFactory1> factory;
  HRESULT h = CreateDXGIFactory1(IID_PPV_ARGS(&factory));
  if (FAILED(h))
    return 4;
  ComPtr<IDXGIAdapter1> adapter;
  h = factory->EnumAdapters1(0, &adapter);
  if (FAILED(h))
    return 5;
  DXGI_ADAPTER_DESC1 info{};
  if (FAILED(adapter->GetDesc1(&info)))
    return 6;
  std::printf("DXGI adapter=%04x:%04x\n", info.VendorId, info.DeviceId);
  if (info.VendorId != 0x8086 || info.DeviceId != 0x0a2e)
    return 7;
  ComPtr<ID3D11Device> dev;
  D3D_FEATURE_LEVEL got{};
  h = D3D11CreateDevice(adapter.Get(), D3D_DRIVER_TYPE_UNKNOWN, nullptr, 0,
                        nullptr, 0, D3D11_SDK_VERSION, &dev, &got, nullptr);
  std::printf("create=0x%08lx feature=%04x\n", static_cast<unsigned long>(h),
              unsigned(got));
  if (FAILED(h) || !dev)
    return 8;
  std::puts("INITIALIZED frames=0");
  return 0;
}
