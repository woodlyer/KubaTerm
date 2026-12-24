# KubaTerm

KubaTerm 是一个轻量级 Windows 原生桌面 SSH 终端与 SFTP 客户端，使用 C++17、Win32 GDI、`libghostty-vt` 与 `libssh2` 构建。它专注于日常远程运维最常用的两件事：高兼容性交互式终端和高速文件传输，并针对中文输入法（IME）下的输入与退格体验做了专门优化。



## 关于库巴大魔王

<p><img src="assets/kuba-logo.png"  alt="库巴大魔王"></p>

这是 KubaTerm 的吉祥物兼“首席折腾官”——库巴大魔王。

传说在很远的服务器大陆，有一座终年冒着热气的机房城堡，里面住着一位绿壳红发、脾气火爆却意外靠谱的大魔王库巴。别的魔王忙着抓公主、喷火、数金币，库巴却被机房里此起彼伏的报警声折磨得睡不着：今天磁盘满了，明天 SSH 断了，后天有人把生产环境当成测试环境，改完配置还忘了备份。

终于有一天，库巴把王冠往桌上一拍：“本王受够了！与其抓公主，不如把所有服务器都管得服服帖帖！”于是他拆下城堡大门上的锁链，拧成第一根网线；把会喷火的尾巴改装成散热风扇；又用龟壳做成了防断线的堡垒。他给自己定下三条规矩：不乱删库、不把密码贴在墙上、不把生产环境当游乐场。

后来，路过的程序员们发现，这位大魔王不仅能在终端里飞快地穿梭于跳板机和 SFTP 目录之间，还特别懂中文输入法的退格痛点——毕竟他自己敲命令时，也常被半个汉字气到喷火。于是大家把他的形象做成了 KubaTerm 的图标和吉祥物：亮蓝底色像机房里永不熄灭的指示灯，白色的 K 是他的名字，下面那道琥珀色光标，就是他的口头禅——“先敲回车，出了事本王顶着。”

从此，库巴大魔王坐镇 KubaTerm，他守着每一台服务器，替每个深夜还在敲命令的人，留着一盏不会熄灭的终端。

## 1. 功能

### SSH 终端
- 多标签页终端（状态指示点、关闭按钮、`+` 新建按钮）；支持 `Ctrl+Alt+Left/Right`、`Ctrl+Tab` / `Ctrl+Shift+Tab` 切换标签，`Ctrl+W` 关闭当前标签。
- **`libghostty-vt` 终端内核**：
  - 完整的 xterm-256color / VT 解析引擎，兼容 `vim`/`neovim`、`tmux`、`htop`、`agy`/`claude` 等现代 TUI。
  - UTF-8、CJK 宽字符（中文占 2 格）、多码点字素簇/Emoji、16/256/真彩色 SGR、下划线/删除线/淡色/粗体样式。
  - 支持 Kitty 键盘协议、同步输出（`?2026`）、Bracketed Paste（`?2004`）、窗口缩放自动 reflow、备用屏幕、块状/竖线/下划线光标。
  - 回滚缓冲区（默认 2000 行，可配置）、滚动条、鼠标滚轮翻页。
  - 基于 `libghostty-vt` 手势的鼠标拖选、双击选词、三击选行；复制自动还原软换行并裁剪行尾空格；右键菜单/右键粘贴、全选、清除回滚。
  - 终端内置查找栏（`Ctrl+Shift+F`，右上角搜索框，支持下一个/上一个、Enter/Shift+Enter）。
  - 会话日志：可按会话或默认开启，输出带时间戳的 UTF-8 日志文件；可通过“工具 > 开始/停止会话日志”随时启停。
  - 输出关键字着色：内置 MobaXterm 风格语法定义（标准关键字 OK/warn/error/info、Unix Shell、Cisco、Perl、SQL），自动对 info/warn/error/success/IP/URL 等关键字着色；设置中心可选择内置语法并叠加自定义正则颜色规则。
  - 会话停止提示：连接关闭后在终端内显示提示，按 `R` 重新连接、按 `Enter` 关闭标签页。
  - 内置多套配色主题：Kuba Dark、One Dark、Dracula、Nord、Solarized Dark/Light、Matrix、Light，可在设置中心切换。
  - 完整 xterm/SGR 鼠标上报与焦点事件（按住 Shift 可临时切回本地选择）。
  - 终端字符严格按固定网格步进绘制（批量行使用固定字符间距，颜色/SGR/选区变化不再导致文本宽度跳动或位置偏移）。
  - 低延迟渲染：输出到达立即重绘（无 16ms 定时器等待）、D2D 立即呈现、输出高亮结果按行缓存、DirectWrite 字形布局缓存。
  - Per-Monitor DPI 高分屏自适应；字体名/字号可配置（默认 `Consolas` + `SimHei` 中文回退）。
- **SSH 协议（`libssh2`）**：
  - 密码、keyboard-interactive、公钥认证、ssh-agent 认证（Pageant / OpenSSH ssh-agent）；未保存密码时在终端内以掩码方式输入（支持重试和取消）；认证成功后询问是否保存密码（跳板机密码同样询问），确认后更新/保存对应会话（DPAPI 或主密码加密）。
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
- 远程目录列表：名称、大小、修改时间、所有者、所属组、权限/图标；目录优先排序。
- **文件冲突处理**：上传/下载遇到同名文件时弹窗选择 覆盖 / 跳过 / 保留两者（自动重命名），并支持“对后续所有文件应用”。
- **传输队列面板**：显示排队中/进行中/完成/失败/已取消任务及进度；支持重试失败任务、清除已完成任务、右键菜单，并可通过工具栏按钮隐藏/显示。
- **Markdown 预览**：内置编辑器打开 `.md`/`.markdown` 文件时显示“源码 / Markdown 预览 / 分屏对照”标签页（`视图`菜单或 `Ctrl+Shift+P` 切换），使用 md4c 解析并由 WebView2 渲染（标题、列表、任务列表、代码块、表格、引用、链接、图片等），编辑时自动刷新，外部链接用系统浏览器打开，WebView2 运行数据放在 `%LOCALAPPDATA%\KubaTerm\WebView2\`。
- **远程文件打开/编辑**：右键“用默认编辑器打开”或双击文件使用基于 Scintilla 的内置语法高亮编辑器（类 MobaXterm，支持 Shift 选择/多选区、原生撤销重做与剪贴板、C/C++、C#、Java、Kotlin、Go、Rust、Python、JS/TS、PHP、Ruby、Perl、Lua、Shell、PowerShell、Batch、SQL、JSON、XML/HTML、CSS、Markdown、INI/配置、YAML 等；带行号、内置工具栏按钮、菜单（文件/编辑/搜索/视图/格式/编码/语法）、查找/查找上下一个、缩放、自动折行、只读预览、语法手动切换、删除行尾空白、制表符转空格、保存后直接回传）；右键“打开”调用 Windows 系统自带应用选择窗口；“打开/再次编辑”会直接覆盖本地临时副本，不再弹出文件冲突；支持“复制文件路径到终端”。
- **SFTP 工具栏**：使用自绘彩色矢量图标（返回上级、下载、上传、刷新、新建文件夹、删除、取消、队列开关），按钮 24×24，默认面板宽度下一行显示；路径栏为可下拉的历史/常用路径组合框（`/`、`/tmp`、`/var/log`、`/etc` 及访问记录）。
- 导航：双击进入目录、Up、路径栏回车跳转、刷新/重连。
- 文件操作：上传（多选/拖拽文件到面板）、上传文件夹（递归）、下载（单文件另存/多文件选目录/文件夹递归下载，右键“下载”会弹出保存位置选择）、右键“下载并复制到剪贴板”、从列表拖拽远程文件/文件夹到桌面或资源管理器（先下载到临时目录，以 MOVE/COPY 拖放，拖放结束自动清理临时文件）、右键新建文件/新建文件夹、重命名、删除、多选删除。
- 备用屏幕滚动（less/vim/man）：滚轮上下翻页时选中区域会随内容同步移动，避免反向滚动后选区错位。
- 512 KB SFTP 读写管线缓冲区，显著提升高延迟线路上传/下载吞吐。
- 传输队列与取消：传输中可点击 Cancel 取消当前/排队传输。
- 传输进度显示在侧边栏底部和状态栏；每个会话使用独立 SFTP SSH 连接，避免与终端 I/O 互相阻塞；SFTP 连接启用 15 秒 SSH keepalive，空闲断线后会自动重连并重试当前操作，避免长时间不用后出现 “cannot open directory (status 0)”。
- 支持中文/UTF-8 文件名。

### 会话与配置
- 会话管理器：左侧会话侧栏 + 图标栏，支持快速连接过滤、双击/右键连接、编辑、删除；会话属性使用标签页（Basic / Network / Terminal），可配置跳板机与代理；密码默认通过 Windows DPAPI 加密存储，也可在设置中心启用主密码加密（PBKDF2 + AES-256-CBC + HMAC-SHA256），配置文件复制到另一台电脑后用同一主密码即可解密。
- 断线重连：`Ctrl+Shift+R` 或 Session > Reconnect，使用当前会话的代理/跳板/认证配置原地重连终端与 SFTP。
- 设置中心：字体、字号、回滚行数、默认退格模式、配色主题、界面语言（简体中文 / English）、默认日志开关与日志目录、自动显示 SFTP、选择即复制（默认开启）、右键粘贴（默认开启，Shift+右键仍可打开菜单）、退出确认。
- 界面中文本地化：默认简体中文界面，可在设置中心一键切换 English；菜单、会话管理器、设置、SFTP 面板、状态栏和弹窗均支持中英文。
- 状态栏：连接状态、终端尺寸/UTF-8、当前退格模式、SFTP/传输状态。
- 配置文件：`KubaTerm.ini`（与 `KubaTerm.exe` 同目录，首次启动自动生成）；运行库缓存、剪贴板/拖拽/编辑临时文件统一放在 `%LOCALAPPDATA%\KubaTerm\`（`runtime\`、`clip\`、`drag\`、`edit\`、`temp\`）。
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
- `Ctrl+W` / `Ctrl+Shift+W` 关闭当前标签
- `Ctrl+Alt+Left/Right` 或 `Ctrl+Tab` / `Ctrl+Shift+Tab` 上一个 / 下一个标签
- `Ctrl+Shift+R` 重新连接当前会话
- `Ctrl+Shift+C` 复制选区 / `Ctrl+Shift+V` 粘贴（也可用 `Ctrl+Insert` / `Shift+Insert`）
- `Ctrl+Shift+F` 查找终端内容（再次确认相同文本查找下一个）
- 连接停止后：`R` 重新连接，`Enter` 关闭标签页
- `F9` 切换 SFTP 面板
- `Ctrl+Plus` / `Ctrl+Minus` 调整终端字号
- 终端内 `Ctrl+C` 等仍正常发送给远程 shell

## 3. 编译

环境：Visual Studio 2022（MSVC x64 + 内置 CMake）与 Windows SDK。仓库包含生成好的 `third_party/libssh2.lib`，以及编译时嵌入 exe 的运行库 DLL 与许可证文本。

一键编译（调用 CMake + MSVC）：

```bat
cd /d D:\tmp\KubaTerm
build.bat
```

版本号保存在根目录 `VERSION` 文件（格式 `主.次.修订`）。每次运行 `build.bat` 会自动把修订号加一，并将版本写入标题栏、关于窗口和 exe 属性（产品名称 `KubaTerm`、产品版本、版权 `KubaTerm.com`）。当前版本：`1.0.36`。

或直接使用 CMake：

```bat
cmake -S . -B build -G "Visual Studio 17 2022" -A x64
cmake --build build --config Release --parallel
```

如需同时构建 SFTP 测试程序，附加 `-DKUBATERM_BUILD_TESTS=ON`。

输出：单个独立可执行文件 `bin\KubaTerm.exe`（内置静态 VC 运行库、`ghostty-vt` / `libssh2` / `zlib` 运行库与许可文本）。首次运行会自动将内置运行库释放到 `%LOCALAPPDATA%\KubaTerm\runtime`，无需随附任何 DLL 或 licenses 目录，直接复制这一个 exe 即可运行。

第三方组件：
- `Scintilla` 4.4.4（内置编辑器内核，编译为静态库嵌入 exe）
- `md4c`（Markdown → HTML，MIT 许可，源码内置）
- `Microsoft Edge WebView2 SDK`（Markdown 预览宿主，静态 Loader，运行时使用系统 WebView2/Edge）
- `libghostty-vt`（MIT 许可，编译时以资源形式嵌入 exe）
- `libssh2` 1.11.x（当前预编为 WinCNG 后端，BSD 许可，编译时以资源形式嵌入 exe；建议后续替换为 OpenSSL 3 后端以原生支持 Ed25519 与新版 OpenSSH 私钥）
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
  runtime_assets.rc.in                           内嵌运行库 DLL 与许可证资源模板
  version.h.in / version.rc.in                   自动版本头与 exe VERSIONINFO 属性模板
VERSION                                           当前版本号（build.bat 自动递增修订号）
tests/
  sftp_transfer_test.cpp / build_sftp_test.bat   SFTP 自动化测试
third_party/
  include/  libssh2.h, libssh2_sftp.h
  libs/     ghostty-vt.dll, libssh2-1.dll, zlib1.dll（编译时嵌入 exe）
  licenses/ LICENSE, zlib-LICENSE.txt（编译时嵌入 exe，可在“帮助 > 开源许可”查看）
  libssh2.lib / libssh2.def
  scintilla/  Scintilla 4.4.4 源码（内置编辑器）
  md4c/       md4c 源码（Markdown 解析）
  webview2/   WebView2 SDK 头文件与 WebView2LoaderStatic.lib
bin/
  KubaTerm.exe（单个独立 exe；运行时自动生成 KubaTerm.ini / KubaTerm.log）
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
- SFTP 支持目录递归上传/下载、取消/暂停/断点续传、远程属性/权限编辑与目录过滤排序。
- 网络链路目前支持单级 SSH 跳板（跳板本身可再经 SOCKS5/HTTP 代理访问），暂不支持多级跳板链和 ProxyJump 配置文件导入；代理仅用于 SSH/SFTP 连接，不支持 UDP 转发。
- 远程编辑使用系统默认关联程序打开临时副本，若编辑器写入方式特殊（替换而非原地写）可能不会触发自动回传，可手动重新上传。
- 内置编辑器为独立窗口，不再始终置顶于 KubaTerm 之上；关闭时保存窗口位置/大小/最大化状态到 `%LOCALAPPDATA%\KubaTerm\editor_window.ini`，下次打开恢复，若位置已超出屏幕则显示在 KubaTerm 窗口左侧（左侧无空间时自动调整到可见区域）。
- 仅实现 SSH 终端与 SFTP，不含 RDP/VNC/X11/FTP 等功能。
- 配置保存在与 `KubaTerm.exe` 同目录的 `KubaTerm.ini`（便携模式），密码使用当前 Windows 用户的 DPAPI 加密。

## 6. 开发说明

- 代码为标准 C++17 + Win32 API，无额外 UI 框架依赖。
- 终端解析与键盘/鼠标/选区/搜索逻辑由 `libghostty-vt` 驱动，桥接代码在 `terminal.cpp`，GDI 绘制在 `terminal_render.inc`。
- 新增 SSH/SFTP 协议能力时，保持网络 I/O 在工作线程中，UI 更新只通过 `PostMessage` 回主线程。
- 提交前请至少执行：`build.bat`、`tests\build_sftp_test.bat` 并运行 SFTP 传输测试。
