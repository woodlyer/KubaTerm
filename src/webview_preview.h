#pragma once
#include "common.h"
#include <memory>

class WebViewPreview {
public:
    WebViewPreview();
    ~WebViewPreview();
    WebViewPreview(const WebViewPreview&) = delete;
    WebViewPreview& operator=(const WebViewPreview&) = delete;

    // Starts WebView2 initialization inside host. fallbackText is shown if the runtime is unavailable.
    void create(HWND host, const std::wstring& fallbackText);
    void setHtml(const std::wstring& html);
    void resize(int width, int height);
    void setVisible(bool visible);
    bool isReady() const;

private:
    struct Impl;
    std::shared_ptr<Impl> impl_;
};
