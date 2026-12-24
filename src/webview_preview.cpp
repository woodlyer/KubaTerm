#include "webview_preview.h"
#include <wrl.h>
#include <WebView2.h>
#include <shlobj.h>
#include <shellapi.h>

using Microsoft::WRL::ComPtr;
using Microsoft::WRL::Callback;

struct WebViewPreview::Impl {
    HWND host = nullptr;
    std::atomic<bool> dead{false};
    bool ready = false;
    bool failed = false;
    bool visible = true;
    std::wstring fallbackText;
    std::wstring pendingHtml;
    ComPtr<ICoreWebView2Controller> controller;
    ComPtr<ICoreWebView2> webview;
    ComPtr<ICoreWebView2Environment> environment;
    int width = 0;
    int height = 0;
};

WebViewPreview::WebViewPreview() : impl_(std::make_shared<Impl>()) {}

WebViewPreview::~WebViewPreview() {
    if (!impl_) return;
    impl_->dead.store(true);
    if (impl_->controller) {
        impl_->controller->Close();
    }
    impl_->controller.Reset();
    impl_->webview.Reset();
    impl_->environment.Reset();
    impl_.reset();
}

void WebViewPreview::create(HWND host, const std::wstring& fallbackText) {
    if (!impl_ || impl_->host == host) return;
    impl_->host = host;
    impl_->fallbackText = fallbackText;
    if (!host) return;
    std::wstring userData = JoinPathW(GetAppDataDir(), L"WebView2");
    SHCreateDirectoryExW(nullptr, userData.c_str(), nullptr);
    auto self = impl_;
    HRESULT hr = CreateCoreWebView2EnvironmentWithOptions(
        nullptr, userData.c_str(), nullptr,
        Callback<ICoreWebView2CreateCoreWebView2EnvironmentCompletedHandler>(
            [self](HRESULT result, ICoreWebView2Environment* env) -> HRESULT {
                if (self->dead.load()) return S_OK;
                if (FAILED(result) || !env) {
                    self->failed = true;
                    if (self->host && IsWindow(self->host))
                        SetWindowTextW(self->host, self->fallbackText.c_str());
                    return S_OK;
                }
                self->environment = env;
                env->CreateCoreWebView2Controller(
                    self->host,
                    Callback<ICoreWebView2CreateCoreWebView2ControllerCompletedHandler>(
                        [self](HRESULT result2, ICoreWebView2Controller* controller) -> HRESULT {
                            if (self->dead.load()) {
                                if (controller) controller->Release();
                                return S_OK;
                            }
                            if (FAILED(result2) || !controller) {
                                self->failed = true;
                                if (self->host && IsWindow(self->host))
                                    SetWindowTextW(self->host, self->fallbackText.c_str());
                                return S_OK;
                            }
                            self->controller = controller;
                            controller->get_CoreWebView2(&self->webview);
                            if (self->webview) {
                                ComPtr<ICoreWebView2Settings> settings;
                                if (SUCCEEDED(self->webview->get_Settings(&settings)) && settings) {
                                    settings->put_AreDevToolsEnabled(FALSE);
                                    settings->put_IsStatusBarEnabled(FALSE);
                                    settings->put_AreDefaultContextMenusEnabled(TRUE);
                                    settings->put_IsScriptEnabled(FALSE);
                                }
                                EventRegistrationToken token{};
                                self->webview->add_NavigationStarting(
                                    Callback<ICoreWebView2NavigationStartingEventHandler>(
                                        [](ICoreWebView2*, ICoreWebView2NavigationStartingEventArgs* args) -> HRESULT {
                                            LPWSTR uri = nullptr;
                                            if (args && SUCCEEDED(args->get_Uri(&uri)) && uri) {
                                                std::wstring u = uri;
                                                CoTaskMemFree(uri);
                                                if (u.rfind(L"http://", 0) == 0 || u.rfind(L"https://", 0) == 0 ||
                                                    u.rfind(L"mailto:", 0) == 0) {
                                                    args->put_Cancel(TRUE);
                                                    ShellExecuteW(nullptr, L"open", u.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
                                                } else if (u != L"about:blank" && u.rfind(L"data:", 0) != 0) {
                                                    args->put_Cancel(TRUE);
                                                }
                                            }
                                            return S_OK;
                                        }).Get(), &token);
                                self->webview->add_NewWindowRequested(
                                    Callback<ICoreWebView2NewWindowRequestedEventHandler>(
                                        [](ICoreWebView2*, ICoreWebView2NewWindowRequestedEventArgs* args) -> HRESULT {
                                            LPWSTR uri = nullptr;
                                            if (args && SUCCEEDED(args->get_Uri(&uri)) && uri) {
                                                std::wstring u = uri;
                                                CoTaskMemFree(uri);
                                                args->put_Handled(TRUE);
                                                if (u.rfind(L"http://", 0) == 0 || u.rfind(L"https://", 0) == 0 ||
                                                    u.rfind(L"mailto:", 0) == 0)
                                                    ShellExecuteW(nullptr, L"open", u.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
                                            }
                                            return S_OK;
                                        }).Get(), &token);
                            }
                            self->ready = true;
                            if (self->host && IsWindow(self->host)) {
                                RECT rc{};
                                GetClientRect(self->host, &rc);
                                controller->put_Bounds(rc);
                                controller->put_IsVisible(self->visible ? TRUE : FALSE);
                            }
                            if (!self->pendingHtml.empty() && self->webview) {
                                self->webview->NavigateToString(self->pendingHtml.c_str());
                            }
                            return S_OK;
                        }).Get());
                return S_OK;
            }).Get());
    if (FAILED(hr)) {
        impl_->failed = true;
        if (host && IsWindow(host)) SetWindowTextW(host, fallbackText.c_str());
    }
}

void WebViewPreview::setHtml(const std::wstring& html) {
    if (!impl_) return;
    impl_->pendingHtml = html;
    if (impl_->ready && impl_->webview) {
        impl_->webview->NavigateToString(html.c_str());
    }
}

void WebViewPreview::resize(int width, int height) {
    if (!impl_) return;
    impl_->width = width;
    impl_->height = height;
    if (impl_->ready && impl_->controller && impl_->host && IsWindow(impl_->host)) {
        RECT rc{0, 0, width, height};
        impl_->controller->put_Bounds(rc);
    }
}

void WebViewPreview::setVisible(bool visible) {
    if (!impl_) return;
    impl_->visible = visible;
    if (impl_->ready && impl_->controller) {
        impl_->controller->put_IsVisible(visible ? TRUE : FALSE);
    }
}

bool WebViewPreview::isReady() const {
    return impl_ && impl_->ready;
}
