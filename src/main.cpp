#include "common.h"
#include "app.h"
#include "ssh_client.h"
#include <objbase.h>

int WINAPI wWinMain(HINSTANCE hInstance, HINSTANCE, PWSTR, int nCmdShow) {
    g_hInst = hInstance;
    EnsureEmbeddedRuntime();
    HRESULT hr = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);
    INITCOMMONCONTROLSEX icc{};
    icc.dwSize = sizeof(icc);
    icc.dwICC = ICC_WIN95_CLASSES | ICC_LISTVIEW_CLASSES | ICC_STANDARD_CLASSES | ICC_BAR_CLASSES | ICC_TAB_CLASSES;
    InitCommonControlsEx(&icc);
    InitNetwork();

    int rc = 0;
    {
        App app;
        rc = app.run(hInstance, nCmdShow);
    }
    if (SUCCEEDED(hr)) CoUninitialize();
    return rc;
}
