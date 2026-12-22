# KubaTerm

KubaTerm 是一个轻量级 Windows 原生桌面 SSH 终端与 SFTP 客户端，使用 C++17、Win32 GDI、`libghostty-vt` 与 `libssh2` 构建。它专注于日常远程运维最常用的两件事：高兼容性交互式终端和高速文件传输，并针对中文输入法（IME）下的输入与退格体验做了专门优化。

项目目录：`D:\tmp\KubaTerm`

## 1. 功能

### SSH 终端
- 多标签页终端（状态指示点、关闭按钮、`+` 新建按钮）。
- **`libghostty-vt` 终端内核**：
  - 完整的 xterm-256color / VT 解析引擎，兼容 `vim`/`neovim`、`tmux`、`htop`、`agy`/`claude` 等现代 TUI。
  - UTF-8、CJK 宽字符（中文占 2 格）、多码点字素簇/Emoji、16/256/真彩色 SGR、下划线/删除线/淡色/粗体样式。
  - 支持 Kitty 键盘协议、同步输出（`?2026`）、Bracketed Paste（`?2004`）、窗口缩放自动 reflow、备用屏幕、块状/竖线/下划线光标。
  - 回滚缓冲区（默认 2000 行，可配置）、滚动条、鼠标滚轮翻页。
  - 基于 `libghostty-vt` 手势的鼠标拖选、双击选词、三击选行；复制自动还原软换行并裁剪行尾空格；右键菜单/右键粘贴、全选、清除回滚。
  - 内置回滚查找（`Ctrl+Shift+F`，支持连续查找）。
  - 完整 xterm/SGR 鼠标上报与焦点事件（按住 Shift 可临时切回本地选择）。
  - Per-Monitor DPI 高分屏自适应；字体名/字号可配置（默认 `Consolas` + `SimHei` 中文回退）。
- **SSH 协议（`libssh2`）**：
  - 密码、keyboard-interactive、公钥认证、ssh-agent 认证（Pageant / OpenSSH ssh-agent）。
  - 支持加密私钥和通行短语；支持 RSA/ECDSA PEM 私钥与 OpenSSH 格式私钥。
  - 主机密钥 SHA256 指纹校验（新主机确认、密钥变更警告），保存在本地配置中。
  - **SSH 跳板（Jump Host / Bastion）**：支持经跳板机转发到目标主机，跳板支持密码、公钥（PEM / OpenSSH 格式自动转换）和 SSH agent 认证；跳板主机密钥同样做指纹校验。终端与 SFTP 均自动复用跳板链路。
  - **代理支持**：SOCKS5（无认证或用户名/密码认证，支持 IPv4/IPv6/域名目标）与 HTTP CONNECT（可选 Basic 代理认证）。配置代理后用于连接跳板机；未配置跳板时直接代理连接目标。
  - PTY 协商内置 RFC 4254 `IUTF8=1` 与 `VERASE=0x7F` 并设置 `LANG=en_US.UTF-8`，避免远端 Linux 退格只删半个汉字。
  - 基于 `WSAEventSelect` + 唤醒事件的事件驱动 I/O（0ms 输入延迟、空闲 0% CPU 唤醒）、Keepalive、窗口尺寸自动同步、断网快速释放。
  - 现代 KEX 算法优先协商。

### 中文输入法 / 退格支持
- 使用 IMM32 Wide 接口（`ImmGetCompositionStringW` 等）和 UTF-8 输入通道。
- IME 组合输入期间（拼音候选未上屏）：
  - `VK_PROCESSKEY` 与组合态按键通过 `DefWindowProcW` 完整交由系统/第三方输入法处理，退格、回车、Esc 不会误发给远程 shell。
  - 内联绘制组合串（带下划线），候选窗定位到终端光标位置；失焦时自动复位组合态。
- 组合结束后：
  - 上屏文本（中文/emoji）以 UTF-8 一次性发送。
  - 之后再按退格，按会话设置发送 `DEL (0x7F)` 或 `BS (^H)`（在 Kitty 键盘协议下按协议编码），由远程 shell 按 UTF-8 字符删除完整汉字。
- 退格模式按会话/全局配置：
  - `DEL (^?)`：xterm 标准，默认。
  - `BS (^H)`：兼容 `stty erase ^H` 的服务器。
- 支持 `Ctrl+Shift+C/V` 复制粘贴、UTF-16 代理对输入。

### SFTP 侧边栏
- 左侧停靠 SFTP 浏览面板（可拖动分隔条调宽，`F9` 显示/隐藏）。
- 远程目录列表：名称、大小、修改时间、文件夹/文件图标；目录优先排序。
- 导航：双击进入目录、Up、路径栏回车跳转、刷新/重连。
- 文件操作：上传（多选/拖拽文件到面板）、上传文件夹（递归）、下载（单文件另存/多文件选目录/文件夹递归下载）、新建文件夹、重命名、删除、多选删除。
- 512 KB SFTP 读写管线缓冲区，显著提升高延迟线路上传/下载吞吐。
- 传输队列与取消：传输中可点击 Cancel 取消当前/排队传输。
- 传输进度显示在侧边栏底部和状态栏；每个会话使用独立 SFTP SSH 连接，避免与终端 I/O 互相阻塞。
- 支持中文/UTF-8 文件名。

### 会话与配置
- 会话管理器：左侧会话侧栏 + 图标栏，支持快速连接过滤、双击/右键连接、编辑、删除；会话属性使用标签页（Basic / Network / Terminal），可配置跳板机与代理；密码、代理密码、跳板密码均通过 Windows DPAPI 加密存储。
- 断线重连：`Ctrl+Shift+R` 或 Session > Reconnect，使用当前会话的代理/跳板/认证配置原地重连终端与 SFTP。
- 设置对话框：字体、字号、回滚行数、默认退格模式、自动显示 SFTP、选择即复制、右键粘贴、退出确认。
- 状态栏：连接状态、终端尺寸/UTF-8、当前退格模式、SFTP/传输状态。
- 配置文件：`KubaTerm.ini`（与 `KubaTerm.exe` 同目录，首次启动自动生成）
- 运行日志：`KubaTerm.log`（与 `KubaTerm.exe` 同目录）

## 2. 运行

```bat
D:\tmp\KubaTerm\bin\KubaTerm.exe
```

首次运行打开会话管理器，点击 New 填写主机、端口、用户名、密码（或私钥）后 Connect；已保存的会话会出现在左侧列表中。

### 命令行参数

```text
KubaTerm.exe [--host HOST] [--port PORT] [--user USER] [--password PASS]
             [--key PRIVATE_KEY] [--passphrase PASS] [--agent] [--bs del|bs]
             [--proxy socks5|http|none] [--proxy-host HOST] [--proxy-port PORT]
             [--proxy-user USER] [--proxy-pass PASS]
             [--jump user@host[:port]] [--jump-port PORT] [--jump-user USER]
             [--jump-pass PASS] [--jump-key FILE] [--jump-passphrase PASS] [--jump-agent]
             [--name SESSION_NAME] [--no-sftp] [--connect]
             [user@host[:port]]
```

- 不带 `--connect`：打开会话管理器并预填参数。
- 带 `--connect`：跳过会话窗口直接连接，适合脚本、快捷方式和自动化测试。
- 示例：
  ```bat
  KubaTerm.exe --host 192.0.2.10 --user demo --password "example" --connect
  KubaTerm.exe --host 127.0.0.1 --port 2222 --user test --key D:\tmp\id_rsa --connect
  KubaTerm.exe 192.0.2.10
  ```

> 命令行 `--password` 会短暂出现在进程命令行中；日常使用建议在会话管理器中保存（DPAPI 加密）。

### 快捷键

- `Ctrl+Shift+N` 新建会话
- `Ctrl+Shift+W` 关闭当前标签
- `Ctrl+Shift+R` 重新连接当前会话
- `Ctrl+Shift+C` 复制选区 / `Ctrl+Shift+V` 粘贴（也可用 `Ctrl+Insert` / `Shift+Insert`）
- `Ctrl+Shift+F` 查找终端内容（再次确认相同文本查找下一个）
- `F9` 切换 SFTP 面板
- `Ctrl+Plus` / `Ctrl+Minus` 调整终端字号
- 终端内 `Ctrl+C` 等仍正常发送给远程 shell

## 3. 编译

环境：Visual Studio 2022（MSVC x64 + 内置 CMake）与 Windows SDK。仓库包含生成好的 `third_party/libssh2.lib` 和运行库 DLL。

一键编译（调用 CMake + MSVC）：

```bat
cd /d D:\tmp\KubaTerm
build.bat
```

或直接使用 CMake：

```bat
cmake -S . -B build -G "Visual Studio 17 2022" -A x64
cmake --build build --config Release --parallel
```

如需同时构建 SFTP 测试程序，附加 `-DKUBATERM_BUILD_TESTS=ON`。

输出：`bin\KubaTerm.exe`、`ghostty-vt.dll`、`libssh2-1.dll`、`zlib1.dll`、`licenses\`。

第三方组件：
- `libghostty-vt`（`ghostty-vt.dll`，MIT 许可）
- `libssh2` 1.11.x（当前预编为 WinCNG 后端，BSD 许可；建议后续替换为 OpenSSL 3 后端以原生支持 Ed25519 与新版 OpenSSH 私钥）
- `zlib`（zlib 许可）
- 头文件 `third_party/include/libssh2.h`、`libssh2_sftp.h` 来自 libssh2 1.11.1

SFTP 传输自动化测试：

```bat
tests\build_sftp_test.bat
tests\sftp_test.exe
```
（测试需要一个本地 SSH/SFTP 测试服务器。）

## 4. 架构

```text
src/
  main.cpp / app.cpp / app_impl.inc / app.h      主窗口、标签栏、会话调度
  ghostty_vt.h / ghostty_vt.cpp                  libghostty-vt 动态加载与 C ABI 封装
  terminal.cpp / terminal_render.inc / terminal.h
                                                 libghostty-vt 终端桥接、IME、GDI 渲染
  ssh_client.cpp / ssh_client.h                  libssh2 传输/认证/事件驱动 Shell 线程
  sftp_client.cpp / sftp_client.h                SFTP 工作线程（512 KB 管线缓冲/目录/操作）
  sftp_panel.cpp / sftp_panel.h                  SFTP 侧边栏 UI
  dialogs.cpp / dialogs.h                        会话管理器、设置、输入框
  config.cpp / config.h                          配置、DPAPI 密码保护、主机密钥
  common.cpp / common.h                          UTF-8、路径、对话框工具
  resource.h / app.rc / app.manifest / app.ico   资源与 Per-Monitor DPI 清单
tests/
  sftp_transfer_test.cpp / build_sftp_test.bat   SFTP 自动化测试
third_party/
  include/  libssh2.h, libssh2_sftp.h
  libs/     ghostty-vt.dll, libssh2-1.dll, zlib1.dll
  licenses/ LICENSE, zlib-LICENSE.txt
  libssh2.lib / libssh2.def
bin/
  KubaTerm.exe, ghostty-vt.dll, libssh2-1.dll, zlib1.dll, licenses/
```

主要模块职责：
- 主窗口（`App::Impl`）：菜单、标签栏、状态栏、会话生命周期、SFTP 面板切换和消息分发。
- 终端（`Terminal`）：基于 `libghostty-vt` 管理 VT 状态、回滚、选区、搜索、鼠标/键盘编码，使用 GDI 双缓冲渲染并处理 IMM32 输入法消息。
- SSH（`ShellConnection`）：每个终端一个后台线程负责连接、认证、channel/PTY（`IUTF8` + `VERASE`）、`WSAEventSelect` 事件驱动非阻塞读写、keepalive 与窗口尺寸变更。
- SFTP（`SftpClient`）：独立 SSH 连接的工作线程 + 任务队列，通过窗口消息把目录列表、操作结果和传输进度投递回 UI。

## 5. 已知限制

- 私钥认证：
  - 支持 RSA/ECDSA PEM 私钥（含口令加密）。
  - 自动检测 OpenSSH 新格式（`BEGIN OPENSSH PRIVATE KEY`），调用系统 `ssh-keygen.exe` 在临时副本上转换为 PEM 后认证（RSA/ECDSA；不修改原文件）。
  - 受当前捆绑的 libssh2 WinCNG 后端限制，Ed25519 私钥文件无法直接签名；可改用 RSA/ECDSA 密钥、密码认证、加载到 ssh-agent，或将 `libssh2` 替换为 OpenSSL 3 后端版本。
- 当前未渲染 Kitty 图形协议 / Sixel 图片（仅保留文本终端与标准 TUI 能力）。
- SFTP 已支持目录递归上传/下载与取消传输；暂不支持编辑远程权限/属性和断点续传。
- 网络链路目前支持单级 SSH 跳板（跳板本身可再经 SOCKS5/HTTP 代理访问），暂不支持多级跳板链和 ProxyJump 配置文件导入；代理仅用于 SSH/SFTP 连接，不支持 UDP 转发。
- 仅实现 SSH 终端与 SFTP，不含 RDP/VNC/X11/FTP 等功能。
- 配置保存在与 `KubaTerm.exe` 同目录的 `KubaTerm.ini`（便携模式），密码使用当前 Windows 用户的 DPAPI 加密。

## 6. 开发说明

- 代码为标准 C++17 + Win32 API，无额外 UI 框架依赖。
- 终端解析与键盘/鼠标/选区/搜索逻辑由 `libghostty-vt` 驱动，桥接代码在 `terminal.cpp`，GDI 绘制在 `terminal_render.inc`。
- 新增 SSH/SFTP 协议能力时，保持网络 I/O 在工作线程中，UI 更新只通过 `PostMessage` 回主线程。
- 提交前请至少执行：`build.bat`、`tests\build_sftp_test.bat` 并运行 SFTP 传输测试。
