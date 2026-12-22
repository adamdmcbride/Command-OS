// Offscreen D3D11 test for a disposable Wine or Proton prefix. Check the
// runtime logs separately for the selected DXVK version and Vulkan adapter.
#define WIN32_LEAN_AND_MEAN
#include <d3d11.h>

extern "C" void entry() {
    auto module = LoadLibraryA("d3d11.dll");
    if (!module) ExitProcess(41);
    auto create = reinterpret_cast<decltype(&D3D11CreateDevice)>(
        GetProcAddress(module, "D3D11CreateDevice"));
    if (!create) ExitProcess(42);
    constexpr D3D_FEATURE_LEVEL level = D3D_FEATURE_LEVEL_11_0;
    D3D_FEATURE_LEVEL selected{};
    ID3D11Device *device = nullptr;
    ID3D11DeviceContext *context = nullptr;
    if (FAILED(create(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, 0, &level, 1,
                      D3D11_SDK_VERSION, &device, &selected, &context))) ExitProcess(43);
    if (!device || !context || selected != level) ExitProcess(44);

    // Use an odd width to exercise row padding. Two passes catch stale reads.
    D3D11_TEXTURE2D_DESC desc{};
    desc.Width = 37;
    desc.Height = 19;
    desc.MipLevels = desc.ArraySize = desc.SampleDesc.Count = 1;
    desc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    desc.BindFlags = D3D11_BIND_RENDER_TARGET;
    ID3D11Texture2D *target = nullptr, *staging = nullptr;
    ID3D11RenderTargetView *view = nullptr;
    if (FAILED(device->CreateTexture2D(&desc, nullptr, &target))) ExitProcess(45);
    if (FAILED(device->CreateRenderTargetView(target, nullptr, &view))) ExitProcess(46);
    desc.Usage = D3D11_USAGE_STAGING;
    desc.BindFlags = 0;
    desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
    if (FAILED(device->CreateTexture2D(&desc, nullptr, &staging))) ExitProcess(47);

    constexpr float colors[][4] = {{1, 0, 0, 1}, {0, 1, 1, 1}};
    constexpr unsigned pixels[] = {0xff0000ff, 0xffffff00};
    for (unsigned i = 0; i < 2; ++i) {
        context->ClearRenderTargetView(view, colors[i]);
        context->CopyResource(staging, target);
        D3D11_MAPPED_SUBRESOURCE data{};
        if (FAILED(context->Map(staging, 0, D3D11_MAP_READ, 0, &data))) ExitProcess(48);
        if (!data.pData || data.RowPitch < 4 * desc.Width) ExitProcess(49);
        for (unsigned y = 0; y < desc.Height; ++y) {
            auto row = static_cast<const BYTE *>(data.pData) + y * data.RowPitch;
            auto rgba = reinterpret_cast<const unsigned *>(row);
            for (unsigned x = 0; x < desc.Width; ++x)
                if (rgba[x] != pixels[i]) ExitProcess(50 + i);
        }
        context->Unmap(staging, 0);
    }
    staging->Release();
    view->Release();
    target->Release();
    context->Release();
    device->Release();
    ExitProcess(0);
}
