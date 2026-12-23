#pragma once
#include "common.h"
#include "config.h"

bool ShowSessionsDialog(HWND owner, AppConfig& cfg, SessionConfig& outCfg,
                        const SessionConfig* prefill = nullptr);
bool ShowSettingsDialog(HWND owner, AppConfig& cfg);
bool ShowAboutDialog(HWND owner);
bool ShowConflictDialog(HWND owner, SftpConflictPrompt& p);
