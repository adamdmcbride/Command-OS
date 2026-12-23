// SPDX-License-Identifier: MIT
// Headless desktop probes for the Iris 5100. Run inside a private X server.
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <cstdlib>
#include <wrl/client.h>
#ifdef NINE
#include <d3d9.h>
#else
#include <d3d11.h>
#include <d3dcompiler.h>
#endif
using Microsoft::WRL::ComPtr;

static void fail(const char *s, long code) {
    std::fprintf(stderr,"FAIL %s code=%08lx\n",s,(unsigned long)code);
    std::exit(1);
}
#define HR(x) do { HRESULT r_=(x); if(FAILED(r_)) fail(#x,r_); } while (false)
static void gpu(unsigned v,unsigned d) {
    std::printf("adapter=%04x:%04x\n",v,d);
    if(v!=0x8086 || d!=0x0a2e) fail("wrong GPU",d);
}
static HWND window() {
    HWND w=CreateWindowA("STATIC","Command graphics test",WS_OVERLAPPEDWINDOW,
                        10,10,300,300,nullptr,nullptr,nullptr,nullptr);
    if(!w) fail("window",GetLastError());
    ShowWindow(w,SW_SHOW);
    return w;
}
static void pump() {
    MSG m;
    while (PeekMessageA(&m,nullptr,0,0,PM_REMOVE)) {
        TranslateMessage(&m);
        DispatchMessageA(&m);
    }
}
#ifdef NINE
int main() {
    std::setbuf(stdout,nullptr);
    std::printf("api=d3d9 bits=%zu\n",sizeof(void*)*8);
    ComPtr<IDirect3D9> api;
    api.Attach(Direct3DCreate9(D3D_SDK_VERSION));
    if(!api) fail("Direct3DCreate9",0);
    D3DADAPTER_IDENTIFIER9 id{};
    HR(api->GetAdapterIdentifier(0,0,&id));
    gpu(id.VendorId,id.DeviceId);
    HWND w=window();
    D3DPRESENT_PARAMETERS p{};
    p.Windowed=TRUE;
    p.hDeviceWindow=w;
    p.BackBufferFormat=D3DFMT_X8R8G8B8;
    p.BackBufferWidth=p.BackBufferHeight=128;
    p.BackBufferCount=1;
    p.SwapEffect=D3DSWAPEFFECT_DISCARD;
    p.PresentationInterval=D3DPRESENT_INTERVAL_IMMEDIATE;
    ComPtr<IDirect3DDevice9> dev;
    HR(api->CreateDevice(0,D3DDEVTYPE_HAL,w,D3DCREATE_HARDWARE_VERTEXPROCESSING,&p,&dev));
    ComPtr<IDirect3DSurface9> read;
    HR(dev->CreateOffscreenPlainSurface(128,128,p.BackBufferFormat,D3DPOOL_SYSTEMMEM,&read,nullptr));
    for(unsigned i=0;i<32;i++) {
        pump();
        DWORD rgba=0xff000000u | (0x12345*i);
        ComPtr<IDirect3DSurface9> src;
        HR(dev->GetBackBuffer(0,0,D3DBACKBUFFER_TYPE_MONO,&src));
        HR(dev->Clear(0,nullptr,D3DCLEAR_TARGET,rgba,1,0));
        HR(dev->GetRenderTargetData(src.Get(),read.Get()));
        D3DLOCKED_RECT lock{};
        HR(read->LockRect(&lock,nullptr,D3DLOCK_READONLY));
        for(int y=0;y<128;y++) {
            const auto row=reinterpret_cast<const DWORD*>(static_cast<char*>(lock.pBits)+y*lock.Pitch);
            for(int x=0;x<128;x++) if((row[x]|0xff000000)!=rgba)fail("D3D9 readback",row[x]);
        }
        HR(read->UnlockRect());
        HR(dev->Present(nullptr,nullptr,nullptr,nullptr));
    }
    Sleep(240);
    std::puts("PASS d3d9 presents=32 checked=524288");
}
#else
// Project 4 Command-Game/godot/foundation/shaders/fx_common_v1.gdshaderinc
static const char kShader[]=R"(
cbuffer Fade : register(b0) { float there; };
float4 vs(uint id:SV_VertexID):SV_Position {
  float2 p=float2((id<<1)&2,id&2);
  return float4(p*2.0-1.0,0.5,1.0);
}
float fx_dither(float2 pixel) {
    return frac(52.9829189 * frac(dot(floor(pixel),float2(0.06711056,0.00583715))));
}
float4 ps(float4 pixel:SV_Position):SV_Target {
    if (fx_dither(pixel.xy)>=there) discard;
    return float4(1,0,1,1);
}
)";
static ComPtr<ID3DBlob> compile(const char *entry,const char *profile) {
    ComPtr<ID3DBlob> code,error;
    HRESULT h=D3DCompile(kShader,sizeof(kShader)-1,"project4",nullptr,nullptr,
                         entry,profile,D3DCOMPILE_ENABLE_STRICTNESS,0,&code,&error);
    if(error)std::fprintf(stderr,"%s\n",static_cast<const char*>(error->GetBufferPointer()));
    HR(h);
    return code;
}
int main(int argc,char**argv) {
    std::setbuf(stdout,nullptr);
    bool present=argc==2 && !std::strcmp(argv[1],"present");
    std::printf("api=d3d11 bits=%zu present=%d\n",sizeof(void*)*8,int(present));
    ComPtr<ID3D11Device> dev;
    ComPtr<ID3D11DeviceContext> ctx;
    D3D_FEATURE_LEVEL got{};
    HR(D3D11CreateDevice(nullptr,D3D_DRIVER_TYPE_HARDWARE,nullptr,0,nullptr,0,
                          D3D11_SDK_VERSION,&dev,&got,&ctx));
    std::printf("feature=%04x\n",unsigned(got));
    ComPtr<IDXGIDevice> dx;
    HR(dev.As(&dx));
    ComPtr<IDXGIAdapter> adapter;
    HR(dx->GetAdapter(&adapter));
    DXGI_ADAPTER_DESC id{};
    HR(adapter->GetDesc(&id));gpu(id.VendorId,id.DeviceId);
    ComPtr<IDXGISwapChain> swap;
    if(present) {
        ComPtr<IDXGIFactory> f;
        HR(adapter->GetParent(IID_PPV_ARGS(&f)));
        DXGI_SWAP_CHAIN_DESC sc{};
        sc.BufferDesc.Width=sc.BufferDesc.Height=256;
        sc.BufferDesc.Format=DXGI_FORMAT_R8G8B8A8_UNORM;
        sc.SampleDesc.Count=1;
        sc.BufferUsage=DXGI_USAGE_RENDER_TARGET_OUTPUT;
        sc.BufferCount=2;
        sc.OutputWindow=window();sc.Windowed=TRUE;
        sc.SwapEffect=DXGI_SWAP_EFFECT_DISCARD;
        HR(f->CreateSwapChain(dev.Get(),&sc,&swap));
    }
    auto v=compile("vs","vs_4_0"),p=compile("ps","ps_4_0");
    ComPtr<ID3D11VertexShader> vs;
    ComPtr<ID3D11PixelShader> ps;
    HR(dev->CreateVertexShader(v->GetBufferPointer(),v->GetBufferSize(),nullptr,&vs));
    HR(dev->CreatePixelShader(p->GetBufferPointer(),p->GetBufferSize(),nullptr,&ps));
    ComPtr<ID3D11Buffer> cb;
    D3D11_BUFFER_DESC bd{};bd.ByteWidth=16;bd.BindFlags=D3D11_BIND_CONSTANT_BUFFER;
    HR(dev->CreateBuffer(&bd,nullptr,&cb));
    D3D11_TEXTURE2D_DESC td{};
    td.Width=td.Height=256;td.MipLevels=td.ArraySize=td.SampleDesc.Count=1;
    td.Format=DXGI_FORMAT_R8G8B8A8_UNORM;
    td.BindFlags=D3D11_BIND_RENDER_TARGET;
    ComPtr<ID3D11Texture2D> target,read;
    HR(dev->CreateTexture2D(&td,nullptr,&target));
    td.Usage=D3D11_USAGE_STAGING;td.BindFlags=0;
    td.CPUAccessFlags=D3D11_CPU_ACCESS_READ;
    HR(dev->CreateTexture2D(&td,nullptr,&read));
    ComPtr<ID3D11RenderTargetView> view;
    HR(dev->CreateRenderTargetView(target.Get(),nullptr,&view));
    D3D11_RASTERIZER_DESC rd{};rd.FillMode=D3D11_FILL_SOLID;rd.CullMode=D3D11_CULL_NONE;
    rd.DepthClipEnable=TRUE;
    ComPtr<ID3D11RasterizerState> raster;
    HR(dev->CreateRasterizerState(&rd,&raster));
    ctx->RSSetState(raster.Get());
    const D3D11_VIEWPORT vp={0,0,256,256,0,1};ctx->RSSetViewports(1,&vp);
    ctx->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    ctx->VSSetShader(vs.Get(),nullptr,0);ctx->PSSetShader(ps.Get(),nullptr,0);
    ctx->PSSetConstantBuffers(0,1,cb.GetAddressOf());
    ctx->OMSetRenderTargets(1,view.GetAddressOf(),nullptr);
    unsigned fma=0;
    uint64_t hash=14695981039346656037ull;
    for(unsigned i=0;i<200;i++) {
        if(present)pump();
        float constants[4]={float(i%5)*0.25f,0,0,0};
        ctx->UpdateSubresource(cb.Get(),0,nullptr,constants,0,0);
        const float zeros[4]{};
        ctx->ClearRenderTargetView(view.Get(),zeros);
        ctx->Draw(3,0);
        ctx->CopyResource(read.Get(),target.Get());
        D3D11_MAPPED_SUBRESOURCE mapped{};
        HR(ctx->Map(read.Get(),0,D3D11_MAP_READ,0,&mapped));
        for(unsigned y=0;y<256;y++) {
            auto row=reinterpret_cast<const uint32_t*>(static_cast<const char*>(mapped.pData)+y*mapped.RowPitch);
            for(unsigned x=0;x<256;x++) {
                uint32_t pixel=row[x];
                if(pixel!=0 && pixel!=0xffff00ffu)fail("color",pixel);
                auto fract=[](float n){return n-std::floor(n);};
                auto visible=[&](float n){return fract(52.9829189f*fract(n))<constants[0];};
                float a=0.06711056f,b=0.00583715f;
                if(bool(pixel)!=visible(x*a+y*b)) {
                    if(visible(std::fma(float(x),a,y*b))!=bool(pixel) &&
                       visible(std::fma(float(y),b,x*a))!=bool(pixel)) {
                        std::printf("frame=%u x=%u y=%u\n",i,x,y);
                        fail("dither",pixel);
                    }
                    ++fma;
                }
                hash^=pixel;hash*=1099511628211ull;
            }
        }
        ctx->Unmap(read.Get(),0);
        if(present) {
            ComPtr<ID3D11Texture2D> back;
            HR(swap->GetBuffer(0,IID_PPV_ARGS(&back)));
            ctx->CopyResource(back.Get(),target.Get());
            HR(swap->Present(0,0));
        }
    }
    HR(dev->GetDeviceRemovedReason());
    Sleep(240);
    std::printf("PASS d3d11 frames=200 pixels=13107200 presents=%d fma=%u hash=%016llx\n",
                present?200:0,fma,(unsigned long long)hash);
}
#endif
