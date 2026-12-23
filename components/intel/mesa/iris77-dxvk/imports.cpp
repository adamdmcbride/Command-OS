// SPDX-License-Identifier: MIT
// Offline qualification of the Windows imports and shader compiler. No GPU.
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <cstdio>
#include <cstring>
#include <d3dcompiler.h>
#include <fstream>
#include <iterator>
#include <string>
#include <windows.h>

static bool loaded(const char *name, const char *function) {
  char path[MAX_PATH], expected[MAX_PATH];
  HMODULE dll = LoadLibraryA(name);
  if (!dll || !GetProcAddress(dll, function)) {
    std::printf("load failure %s %lu\n", name, GetLastError());
    return false;
  }
  DWORD n = GetModuleFileNameA(dll, path, sizeof(path));
  DWORD m = GetFullPathNameA(name, sizeof(expected), expected, nullptr);
  if (n == 0 || n >= sizeof(path) || m == 0 || m >= sizeof(expected))
    return false;
  std::printf("module %s %s\n", path, function);
  return _stricmp(path, expected) == 0;
}
static bool stage(const std::string &text, const char *name,
                  const char *profile) {
  ID3DBlob *code = nullptr, *diagnostic = nullptr;
  HRESULT hr =
      D3DCompile(text.data(), text.size(), "project4", nullptr, nullptr, name,
                 profile, D3DCOMPILE_ENABLE_STRICTNESS, 0, &code, &diagnostic);
  if (diagnostic) {
    std::printf("compiler %s\n", (const char *)diagnostic->GetBufferPointer());
    diagnostic->Release();
  }
  if (FAILED(hr) || !code)
    return false;
  std::printf("%s bytes=%zu\n", profile, size_t(code->GetBufferSize()));
  bool ok = code->GetBufferSize() > 32 &&
            !std::memcmp(code->GetBufferPointer(), "DXBC", 4);
  code->Release();
  return ok;
}
int main(int argc, char **argv) {
  std::setbuf(stdout, nullptr);
  if (argc != 2)
    return 2;
  std::ifstream f(argv[1], std::ios::binary);
  std::string src{std::istreambuf_iterator<char>(f), {}};
  const std::string open = "kShader[]=R\"(";
  auto pos = src.find(open);
  if (pos == std::string::npos)
    return 3;
  pos += open.size();
  auto end = src.find(")\";", pos);
  if (end == std::string::npos)
    return 4;
  auto text = src.substr(pos, end - pos);
  if (!stage(text, "vs", "vs_4_0") || !stage(text, "ps", "ps_4_0"))
    return 5;
  if (!loaded("d3d9.dll", "Direct3DCreate9") ||
      !loaded("dxgi.dll", "CreateDXGIFactory1") ||
      !loaded("d3d11.dll", "D3D11CreateDevice"))
    return 6;
  std::printf("PASS bits=%zu imports=3 stages=2 no_device=1\n",
              sizeof(void *) * 8);
}
