typedef void *HANDLE;
typedef unsigned long DWORD;
__declspec(dllimport) HANDLE __stdcall CreateFileW(const unsigned short *, DWORD, DWORD, void *, DWORD, DWORD, HANDLE);
__declspec(dllimport) int __stdcall WriteFile(HANDLE, const void *, DWORD, DWORD *, void *);
__declspec(dllimport) int __stdcall CloseHandle(HANDLE);
__declspec(dllimport) __declspec(noreturn) void __stdcall ExitProcess(unsigned int);

void entry(void)
{
    static const char marker[] = "ARM Proton executed this x86-64 Windows program\n";
    DWORD written = 0;
    HANDLE file = CreateFileW(L"C:\\command-probe.txt", 0x40000000, 1, 0, 2, 0x80, 0);
    if (file == (HANDLE)-1)
        ExitProcess(51);
    if (!WriteFile(file, marker, sizeof(marker) - 1, &written, 0) || written != sizeof(marker) - 1)
        ExitProcess(52);
    CloseHandle(file);
    ExitProcess(37);
}
