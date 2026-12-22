#pragma once

#define IDI_APPICON 101
#define IDR_MAINMENU 102

#define IDD_SESSIONS 201
#define IDD_SETTINGS 202
#define IDD_ABOUT 203
#define IDD_INPUTBOX 204

// Menu commands
#define IDM_SESSION_NEW        40001
#define IDM_SESSION_MANAGER    40002
#define IDM_SESSION_SAVED      40003
#define IDM_SESSION_DISCONNECT 40004
#define IDM_SESSION_CLOSE      40005
#define IDM_SESSION_EXIT       40006

#define IDM_EDIT_COPY          40101
#define IDM_EDIT_PASTE         40102
#define IDM_EDIT_SELECTALL     40103
#define IDM_EDIT_CLEAR         40104
#define IDM_EDIT_FIND          40105

#define IDM_VIEW_SFTP          40201
#define IDM_VIEW_FONT_INC      40202
#define IDM_VIEW_FONT_DEC      40203

#define IDM_TOOLS_SETTINGS     40301
#define IDM_HELP_ABOUT         40401

#define IDM_SESSION_SAVED_BASE 41000

// Sessions dialog controls
#define IDC_SESSION_LIST   1001
#define IDC_NEW            1002
#define IDC_DELETE         1003
#define IDC_SAVE           1004
#define IDC_NAME           1010
#define IDC_HOST           1011
#define IDC_PORT           1012
#define IDC_USER           1013
#define IDC_AUTH           1014
#define IDC_PASSWORD       1015
#define IDC_KEYFILE        1016
#define IDC_BROWSEKEY      1017
#define IDC_PASSPHRASE     1018
#define IDC_BACKSPACE      1019
#define IDC_SHOWSFTP       1020

// Settings controls
#define IDC_SET_FONT          1101
#define IDC_SET_FONTSIZE      1102
#define IDC_SET_SCROLLBACK    1103
#define IDC_SET_BACKSPACE     1104
#define IDC_SET_AUTOSFTP      1105
#define IDC_SET_CONFIRMCLOSE  1106
#define IDC_SET_COPYONSELECT  1107
#define IDC_SET_RIGHTCLICK    1108

// Input box controls
#define IDC_INPUT_PROMPT 1201
#define IDC_INPUT_EDIT   1202

// SFTP panel controls
#define IDC_SFTP_TITLE    2001
#define IDC_SFTP_PATH     2002
#define IDC_SFTP_UP       2003
#define IDC_SFTP_REFRESH  2004
#define IDC_SFTP_UPLOAD   2005
#define IDC_SFTP_DOWNLOAD 2006
#define IDC_SFTP_MKDIR    2007
#define IDC_SFTP_DELETE   2008
#define IDC_SFTP_RENAME   2009
#define IDC_SFTP_LIST     2010
#define IDC_SFTP_STATUS   2011
#define IDC_SFTP_UPLOAD_DIR 2012
#define IDC_SFTP_CANCEL   2013

#define IDR_ACCEL 103
