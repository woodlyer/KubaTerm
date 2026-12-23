#pragma once
#include "common.h"
#include "config.h"
#include "sftp_client.h"

bool ShowSessionsDialog(HWND owner, AppConfig& cfg, SessionConfig& outCfg,
                        const SessionConfig* prefill = nullptr);
bool ShowSettingsDialog(HWND owner, AppConfig& cfg);
bool ShowAboutDialog(HWND owner);
bool ShowConflictDialog(HWND owner, SftpConflictPrompt& p);
bool ShowKnownHostsDialog(HWND owner, AppConfig& cfg);
bool ShowSftpPropertiesDialog(HWND owner, const SftpEntry& entry, uint32_t& outMode);
void ShowLicensesDialog(HWND owner);
bool ShowPasswordPromptDialog(HWND owner, const std::wstring& title, const std::wstring& prompt, std::wstring& value);
bool ShowHighlightRulesDialog(HWND owner, AppConfig& cfg);
