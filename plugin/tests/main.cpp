#include <gtest/gtest.h>

#include <objbase.h>
#include <windows.h>

// DLL なら SDK の dllmain.cpp がすること。
void* moduleHandle = nullptr;
bool InitModule();
bool DeinitModule();

int main(int argc, char** argv)
{
    ::testing::InitGoogleTest(&argc, argv);
    if (FAILED(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED)))
        return 1;
    moduleHandle = GetModuleHandleW(nullptr);
    InitModule();
    const int result = RUN_ALL_TESTS();
    DeinitModule();
    CoUninitialize();
    return result;
}
