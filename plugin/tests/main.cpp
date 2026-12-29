#define DOCTEST_CONFIG_IMPLEMENT
#include "doctest.h"

#include <objbase.h>
#include <windows.h>

#include "vstgui/lib/platform/platformfactory.h"
#include "vstgui/lib/platform/win32/win32factory.h"

// DLL なら SDK の dllmain.cpp がすること。
void* moduleHandle = nullptr;
bool InitModule();
bool DeinitModule();

int main(int argc, char** argv) {
    if (FAILED(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED))) return 1;
    moduleHandle = GetModuleHandleW(nullptr);
    InitModule();
    // テストの実行ファイルはバンドルの中に無いので、ソースの uidesc を読ませる。
    VSTGUI::getPlatformFactory().asWin32Factory()->setResourceBasePath(SPN_RESOURCE_DIR);
    const int result = doctest::Context(argc, argv).run();
    DeinitModule();
    CoUninitialize();
    return result;
}
