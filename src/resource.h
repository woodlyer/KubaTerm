#pragma once

#define IDI_APPICON 101
#define IDR_MAINMENU 102

#define IDD_SESSIONS 201
#define IDD_SETTINGS 202
#define IDD_ABOUT 203
#define IDD_INPUTBOX 204
#define IDD_CONFLICT 205
#define IDD_KNOWNHOSTS 206
#define IDD_PROPS 207
#define IDD_LICENSES 208
#define IDD_PASSWORDPROMPT 209
#define IDD_HIGHLIGHTS 210

// Menu commands
#define IDM_SESSION_NEW        40001
#define IDM_SESSION_MANAGER    40002
#define IDM_SESSION_SAVED      40003
#define IDM_SESSION_DISCONNECT 40004
#define IDM_SESSION_CLOSE      40005
#define IDM_SESSION_EXIT       40006
#define IDM_SESSION_RECONNECT  40007
#define IDM_SESSION_PREV_TAB   40008
#define IDM_SESSION_NEXT_TAB   40009

#define IDM_EDIT_COPY          40101
#define IDM_EDIT_PASTE         40102
#define IDM_EDIT_SELECTALL     40103
#define IDM_EDIT_CLEAR         40104
#define IDM_EDIT_FIND          40105

#define IDM_VIEW_SFTP          40201
#define IDM_VIEW_FONT_INC      40202
#define IDM_VIEW_FONT_DEC      40203
#define IDM_VIEW_BROADCAST     40204

#define IDM_TOOLS_SETTINGS     40301
#define IDM_TOOLS_TOGGLE_LOG   40302
#define IDM_TOOLS_KNOWNHOSTS   40303
#define IDM_HELP_ABOUT         40401
#define IDM_HELP_LICENSES      40402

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
#define IDC_TABS           1030
#define IDC_JUMP_EN        1031
#define IDC_JUMP_HOST      1032
#define IDC_JUMP_PORT      1033
#define IDC_JUMP_USER      1034
#define IDC_JUMP_AUTH      1035
#define IDC_JUMP_PASSWORD  1036
#define IDC_JUMP_KEYFILE   1037
#define IDC_JUMP_BROWSEKEY 1038
#define IDC_JUMP_PASSPHRASE 1039
#define IDC_PROXY_TYPE     1040
#define IDC_PROXY_HOST     1041
#define IDC_PROXY_PORT     1042
#define IDC_PROXY_USER     1043
#define IDC_PROXY_PASS     1044
#define IDC_LOGSESSION     1045
#define IDC_SAVESECRETS    1046

// Session dialog static labels / page markers
#define IDC_STATIC_NAME     1301
#define IDC_STATIC_HOST     1302
#define IDC_STATIC_PORT     1303
#define IDC_STATIC_USER     1304
#define IDC_STATIC_AUTH     1305
#define IDC_STATIC_PASSWORD 1306
#define IDC_STATIC_KEY      1307
#define IDC_STATIC_PASS     1308
#define IDC_BASIC_HINT      1309
#define IDC_GROUP_JUMP      1320
#define IDC_STATIC_JHOST    1321
#define IDC_STATIC_JPORT    1322
#define IDC_STATIC_JUSER    1323
#define IDC_STATIC_JAUTH    1324
#define IDC_STATIC_JPASS    1325
#define IDC_STATIC_JKEY     1326
#define IDC_STATIC_JKEYPASS 1327
#define IDC_GROUP_PROXY     1328
#define IDC_STATIC_PTYPE    1329
#define IDC_STATIC_PHOST    1330
#define IDC_STATIC_PPORT    1331
#define IDC_STATIC_PUSER    1332
#define IDC_STATIC_PPASS    1333
#define IDC_STATIC_BS       1340
#define IDC_TERM_HINT       1341

// Settings controls
#define IDC_SET_FONT          1101
#define IDC_SET_FONTSIZE      1102
#define IDC_SET_SCROLLBACK    1103
#define IDC_SET_BACKSPACE     1104
#define IDC_SET_AUTOSFTP      1105
#define IDC_SET_CONFIRMCLOSE  1106
#define IDC_SET_COPYONSELECT  1107
#define IDC_SET_RIGHTCLICK    1108
#define IDC_SET_THEME         1109
#define IDC_SET_LANG          1110
#define IDC_SET_AUTOLOG       1111
#define IDC_SET_LOGFOLDER     1112
#define IDC_SET_BROWSE_LOG    1113
#define IDC_SET_LOCALPANE     1114
#define IDC_SET_LOGMAX        1115
#define IDC_SET_EDITOR        1116
#define IDC_SET_BROWSE_EDITOR 1117
#define IDC_SET_CONFIRMPASTE  1118
#define IDC_SET_PORTABLE      1119
#define IDC_SET_MASTERPASS    1120
#define IDC_SET_HIGHLIGHTS    1121

// Input box controls
#define IDC_INPUT_PROMPT 1201
#define IDC_INPUT_EDIT   1202

// Conflict dialog controls
#define IDC_CONFLICT_INFO      1401
#define IDC_CONFLICT_OVERWRITE 1402
#define IDC_CONFLICT_SKIP      1403
#define IDC_CONFLICT_RENAME    1404
#define IDC_CONFLICT_APPLYALL  1405

// Known hosts dialog controls
#define IDC_KH_LIST    1501
#define IDC_KH_DELETE  1502
#define IDC_KH_COPY    1503
#define IDC_KH_CLOSE   1504

// SFTP properties dialog
#define IDC_PROP_INFO  1601
#define IDC_PROP_MODE  1602

// License dialog
#define IDC_LICENSE_TEXT 1701
#define IDC_ABOUT_VERSION 2201

// Password prompt dialog
#define IDC_PW_PROMPT 1801
#define IDC_PW_EDIT   1802

// Highlight rules dialog controls
#define IDC_HL_ENABLED   1901
#define IDC_HL_LIST      1902
#define IDC_HL_PATTERN   1903
#define IDC_HL_FG        1904
#define IDC_HL_BG        1905
#define IDC_HL_CASE      1906
#define IDC_HL_UNDERLINE 1907
#define IDC_HL_ADD       1908
#define IDC_HL_DELETE    1909
#define IDC_HL_PRESETS   1910
#define IDC_HL_SYNTAX    1911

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
#define IDC_SFTP_LOCAL_PATH 2014
#define IDC_SFTP_LOCAL_UP   2015
#define IDC_SFTP_LOCAL_LIST 2016
#define IDC_SFTP_QUEUE_TITLE 2017
#define IDC_SFTP_QUEUE_LIST 2018
#define IDC_SFTP_RETRY      2019
#define IDC_SFTP_CLEAR_DONE 2020
#define IDC_SFTP_FILTER    2021
#define IDC_SFTP_PAUSE     2022
#define IDC_SFTP_QUEUE_TOGGLE 2023

#define IDR_ACCEL 103
