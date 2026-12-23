#pragma once
#include "common.h"
#include "config.h"

class Terminal {
public:
    Terminal();
    ~Terminal();

    bool create(HWND parent, HWND notify, int sessionId);
    void destroy();
    HWND hwnd() const;

    void setCallbacks(std::function<void(const std::string&)> onSend,
                      std::function<void(int, int)> onResize,
                      std::function<void(const std::wstring&)> onTitle);

    void feed(const std::string& data);
    void appendSystem(const std::wstring& text);
    void setConnected(bool connected);
    void applyConfig(const AppConfig& cfg);
    void setBackspaceMode(int mode);
    void setCwdCallback(std::function<void(const std::string&)> cb);
    void beginPasswordPrompt(const std::wstring& prompt,
                             std::function<void(const std::string&)> onSubmit,
                             std::function<void()> onCancel);
    void cancelPasswordPrompt();
    bool isPasswordPromptActive() const;
    void showEndedPrompt(const std::wstring& reason, bool canRestart,
                         std::function<void()> onRestart, std::function<void()> onClose);
    void clearEndedState();
    int backspaceMode() const;

    int cols() const;
    int rows() const;

    void focusTerminal();
    void copySelection();
    void pasteClipboard();
    void selectAll();
    void clearScrollback();
    void resetTerminal();
    bool findText(const std::wstring& text, bool findNext, bool backward = false);
    void showFindBar();
    void hideFindBar();
    bool startLogging(const std::wstring& path);
    void stopLogging();
    bool isLogging() const;

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};
