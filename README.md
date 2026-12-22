# GobaXterm

GobaXterm 是一个独立实现的 Windows 桌面 SSH 终端与 SFTP 客户端，使用 C++17、Win32 GDI 和 libssh2 从零编写。它专注于日常远程运维最常用的两件事：交互式终端和文件传输，并特别处理了中文输入法（IME）下的输入与退格体验。

项目目录：`D:\tmp\GobaXterm`

## 1. 功能

### SSH 终端
- 多标签页终端（状态指示点、关闭按钮、`+` 新建按钮）。
- 内置 VT100/xterm 终端模拟器：
  - UTF-8、CJK 宽字符（中文占 2 格）、组合字符、16/256/真彩色 SGR。
  - 常用 CSI/ESC/OSC 序列：光标移动、滚动区域、插入/删除行列、清屏、备用屏幕、bracketed paste、窗口标题等。
  - 回滚缓冲区（默认 2000 行，可配置）、滚动条、鼠标滚轮翻页。
  - 鼠标拖选、双击选词、复制/粘贴、右键菜单、全选、清除回滚。
  - 回滚查找（`Ctrl+Shift+F`，区分大小写不敏感，支持连续查找）。
  - xterm 鼠标上报（1000/1002/1003/1006 与焦点事件；按住 Shift 可临时切回本地选择）。
  - OSC 52 剪贴板设置/查询。
  - 字体名/字号可配置（默认 Consolas + Microsoft YaHei 字体回退）。
- SSH 协议（libssh2）：
  - 密码、keyboard-interactive、公钥认证、ssh-agent 认证（Pageant / OpenSSH ssh-agent）。
  - 支持加密私钥和通行短语；支持 RSA/ECDSA PEM 私钥与 OpenSSH 格式私钥。
  - 主机密钥 SHA256 指纹校验（新主机确认、密钥变更警告），保存在本地配置中。
  - Keepalive、PTY 随窗口尺寸自动调整。
  - 现代 KEX 算法优先协商。
- 剪贴板：中文粘贴（UTF-8，换行统一为 `\r`）、复制自动裁剪行尾空格与尾部空行。

### 中文输入法 / 退格支持
- 使用 IMM32 Wide 接口（`ImmGetCompositionStringW` 等）和 UTF-8 输入通道。
- IME 组合输入期间（拼音候选未上屏）：
  - 退格、回车、Esc 等按键完全交给 IME 处理，不会发送给远程 shell。
  - 内联绘制组合串（带下划线），候选窗定位到终端光标位置。
- 组合结束后：
  - 上屏文本（中文/emoji）以 UTF-8 一次性发送。
  - 之后再按退格，按会话设置发送 `DEL (0x7F)` 或 `BS (^H)`，由远程 shell 按 UTF-8 字符删除完整汉字。
- 退格模式按会话/全局配置：
  - `DEL (^?)`：xterm 标准，默认。
  - `BS (^H)`：兼容 `stty erase ^H` 的服务器。
- 支持 `Ctrl+Shift+C/V` 复制粘贴、UTF-16 代理对输入。

### SFTP 侧边栏
- 左侧停靠 SFTP 浏览面板（可拖动分隔条调宽，F9 显示/隐藏）。
- 远程目录列表：名称、大小、修改时间、文件夹/文件图标；目录优先排序。
- 导航：双击进入目录、Up、路径栏回车跳转、刷新/重连。
- 文件操作：上传（多选/拖拽文件到面板）、上传文件夹（递归）、下载（单文件另存/多文件选目录/文件夹递归下载）、新建文件夹、重命名、删除、多选删除。
- 传输队列与取消：传输中可点击 Cancel 取消当前/排队传输。
- 传输进度显示在侧边栏底部和状态栏；每个会话使用独立 SFTP SSH 连接，避免与终端 I/O 互相阻塞。
- 支持中文/UTF-8 文件名。

### 会话与配置
- 会话管理器：新建、保存、删除、双击连接；密码通过 Windows DPAPI 加密存储。
- 设置对话框：字体、字号、回滚行数、默认退格模式、自动显示 SFTP、选择即复制、右键粘贴、退出确认。
- 状态栏：连接状态、终端尺寸/UTF-8、当前退格模式、SFTP/传输状态。
- 配置文件：`%APPDATA%\GobaXterm\GobaXterm.ini`
- 运行日志：`%APPDATA%\GobaXterm\GobaXterm.log`

## 2. 运行

```bat
D:\tmp\GobaXterm\bin\GobaXterm.exe
```

首次运行打开会话管理器，点击 New 填写主机、端口、用户名、密码（或私钥）后 Connect；已保存的会话会出现在左侧列表中。

### 命令行参数

```text
GobaXterm.exe [--host HOST] [--port PORT] [--user USER] [--password PASS]
              [--key PRIVATE_KEY] [--passphrase PASS] [--agent] [--bs del|bs]
              [--name SESSION_NAME] [--no-sftp] [--connect]
              [user@host[:port]]
```

- 不带 `--connect`：打开会话管理器并预填参数。
- 带 `--connect`：跳过会话窗口直接连接，适合脚本、快捷方式和自动化测试。
- 示例：
  ```bat
  GobaXterm.exe --host 192.0.2.10 --user demo --password "example" --connect
  GobaXterm.exe --host 127.0.0.1 --port 2222 --user test --key D:\tmp\id_rsa --connect
  GobaXterm.exe 192.0.2.10
  ```

> 命令行 `--password` 会短暂出现在进程命令行中；日常使用建议在会话管理器中保存（DPAPI 加密）。

### 快捷键

- `Ctrl+Shift+N` 新建会话
- `Ctrl+Shift+W` 关闭当前标签
- `Ctrl+Shift+C` 复制选区 / `Ctrl+Shift+V` 粘贴（也可用 `Ctrl+Insert` / `Shift+Insert`）
- `Ctrl+Shift+F` 查找终端内容（再次确认相同文本查找下一个）
- `F9` 切换 SFTP 面板
- `Ctrl+Plus` / `Ctrl+Minus` 调整终端字号
- 终端内 `Ctrl+C` 等仍正常发送给远程 shell

## 3. 编译

环境：Visual Studio 2022（MSVC x64）+ Windows SDK。仓库包含生成好的 `third_party/libssh2.lib` 和运行库 DLL。

```bat
cd /d D:\tmp\GobaXterm
build.bat
```

输出：`bin\GobaXterm.exe`、`libssh2-1.dll`、`zlib1.dll`、`licenses\`。

第三方组件：
- libssh2 1.11.x（WinCNG 后端，BSD 许可）
- zlib（zlib 许可）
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
  terminal.cpp / terminal_vt.inc / terminal_render.inc / terminal.h
                                                 VT 解析、屏幕缓冲、IME、GDI 渲染
  ssh_client.cpp / ssh_client.h                 libssh2 传输/认证/Shell 线程
  sftp_client.cpp / sftp_client.h               SFTP 工作线程（传输/目录/操作）
  sftp_panel.cpp / sftp_panel.h                 SFTP 侧边栏 UI
  dialogs.cpp / dialogs.h                       会话管理器、设置、输入框
  config.cpp / config.h                         配置、DPAPI 密码保护、主机密钥
  common.cpp / common.h                         UTF-8、路径、对话框工具
  resource.h / app.rc / app.manifest / app.ico  资源与清单
tests/
  sftp_transfer_test.cpp / build_sftp_test.bat   SFTP 自动化测试
third_party/
  include/  libssh2.h, libssh2_sftp.h
  libs/     libssh2-1.dll, zlib1.dll
  licenses/ libssh2/LICENSE, zlib-LICENSE.txt
  libssh2.lib / libssh2.def
bin/
  GobaXterm.exe, libssh2-1.dll, zlib1.dll, licenses/
```

主要模块职责：
- 主窗口（`App::Impl`）：菜单、标签栏、状态栏、会话生命周期、SFTP 面板切换和消息分发。
- 终端（`Terminal`）：字节流 -> UTF-8 解码 -> VT 解析 -> 屏幕网格/回滚缓冲 -> GDI 双缓冲渲染；处理键盘、鼠标选择、剪贴板与 IMM32 输入法消息。
- SSH（`ShellConnection`）：每个终端一个后台线程负责连接、认证、channel/PTY、非阻塞读写、keepalive 与窗口尺寸变更。
- SFTP（`SftpClient`）：独立 SSH 连接的工作线程 + 任务队列，通过窗口消息把目录列表、操作结果和传输进度投递回 UI。

## 5. 已知限制

- 私钥认证：
  - 支持 RSA/ECDSA PEM 私钥（含口令加密）。
  - 自动检测 OpenSSH 新格式（`BEGIN OPENSSH PRIVATE KEY`），调用系统 `ssh-keygen.exe` 在临时副本上转换为 PEM 后认证（RSA/ECDSA；不修改原文件）。
  - 受捆绑的 libssh2 WinCNG 后端限制，Ed25519 私钥文件无法直接签名；可改用 RSA/ECDSA 密钥、密码认证，或把密钥加载到 ssh-agent 后使用 SSH agent 认证。
- 终端模拟覆盖常用 xterm-256color 功能，支持鼠标上报/焦点事件/OSC 52，但未实现 Sixel、超链接、Kitty 图形协议等高级扩展；候选窗由系统 IME 绘制。
- SFTP 已支持目录递归上传/下载与取消传输；暂不支持编辑远程权限/属性和断点续传。
- 仅实现 SSH 终端与 SFTP，不含 RDP/VNC/X11/FTP 等功能。
- 配置按当前 Windows 用户保存在 `%APPDATA%\GobaXterm`，密码使用 DPAPI 加密。

## 6. 开发说明

- 代码为标准 C++17 + Win32 API，无额外 UI 框架依赖。
- 新增终端能力时，优先在 `terminal_vt.inc` 中实现解析逻辑，并在 `terminal_render.inc` 中处理显示；输入/IME 逻辑集中在 `terminal.cpp`。
- 新增 SSH/SFTP 协议能力时，保持网络 I/O 在工作线程中，UI 更新只通过 `PostMessage` 回主线程。
- 提交前请至少执行：`build.bat`、`tests\build_sftp_test.bat` 并运行 SFTP 传输测试。
