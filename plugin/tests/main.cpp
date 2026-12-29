#define DOCTEST_CONFIG_IMPLEMENT
#include "doctest.h"

#include <objbase.h>
#include <windows.h>

// DLL なら SDK の dllmain.cpp がすること。
void* moduleHandle = nullptr;
bool InitModule();
bool DeinitModule();

int main(int argc, char** argv) {
    if (FAILED(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED))) return 1;
    moduleHandle = GetModuleHandleW(nullptr);
    InitModule();
    const int result = doctest::Context(argc, argv).run();
    DeinitModule();
    CoUninitialize();
    return result;
}
