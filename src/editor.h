#pragma once
#include "common.h"

// Opens a lightweight built-in text editor window for a locally downloaded copy of a file.
// onSaved is invoked after the file is written successfully.
void ShowInternalEditor(HWND owner, const std::wstring& localPath, const std::wstring& displayName,
                        std::function<void(const std::wstring&)> onSaved);
