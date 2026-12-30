# OSG + Qt 三维场景演示（OSG_Qt）

基于 **Qt 6 + Qt Advanced Docking System (ADS) + OpenSceneGraph (OSG)** 的 Windows 桌面三维场景演示程序：在 Qt 主窗口中嵌入 OSG 三维视图，展示日地月系统与多架各自独立航线的动态飞机，并通过停靠面板和自然语言「场景助手」控制场景。

> 仓库已包含 **可直接运行的 Windows x64 程序**（`run/`，约 53 MB，自带 Qt、OSG、MinGW/MSVC 运行库与场景资源），也包含全部源码、预编译桥接 DLL 与构建说明。

---

## 一、直接运行（推荐先看这里）

1. 进入 `run/` 目录，双击 **`OSG_Qt_sub.exe`**。
2. 无需安装 Qt / OSG / 编译器；程序会自动加载同目录的 DLL、`osgPlugins-3.6.5/`、`assets/` 与 `config/`。
3. 首次启动时，右下角「场景助手」会提示无法读取 API Key，这是正常的——**仓库不包含任何密钥**。场景浏览、飞机编辑、视角与播放控制仍可正常使用。
4. 如需使用场景助手：点击右下角面板右上角的 **「模型设置」**，输入模型名称与 API Key 并保存（立即生效），或按下方「场景助手配置」放置密钥文件。

环境要求：Windows 10 / 11 x64，支持 OpenGL 的显卡驱动；场景助手需要能访问模型服务（默认阿里云百炼北京地域兼容接口）。

更详细的运行目录说明见 [`run/启动说明.txt`](run/启动说明.txt)。

---

## 二、功能概览

| 模块 | 说明 |
|---|---|
| 三维场景 | 太阳、地球（自转 + 公转）、月球（绕地公转）、太阳系星空；地球表面有北京静态飞机 + 多架动态飞机；每架飞机可独立设置速度、巡航高度、航路点航线与航迹拖尾 |
| 多机编队 | 最多 16 架飞机，可删到 0 架；删空后可从 #1 重新添加，新编号取当前未占用的最小编号（删除后编号可复用）；共用仿真时钟，统一响应播放 / 暂停 / 继续 / 复位与调速；航迹颜色与飞机逐一对应 |
| 面板（ADS） | 左侧「飞机与航线」、右侧「控制面板」、底部「对象信息 / 状态」与「场景助手」；支持停靠、浮动、标签页、显隐与布局记忆（`HKCU\Software\OSG_Qt\OSG_Qt_sub`） |
| 播放与视角 | 播放 / 暂停 / 继续 / 复位；调速滑杆 + 精确倍率输入框（0.25× ~ 4.00×）；4 个预设视角（日地月整体、地月系统、地球近景、飞机跟随）约 0.85 秒平滑过渡；通用参数化轨道相机（目标/距离/方位角/俯仰角/固定机位/视线锁定，如「跟随月球并锁定月球→地球方向」） |
| 对象信息 | 「对象信息 / 状态」面板顶部「当前对象」下拉框可切换查看：当前选中飞机 / 太阳 / 地球 / 月球（仅查看，不影响场景运行）；天体显示半径、轨道、公转/自转周期、倾角、相位、距日距离与实时世界坐标 |
| 场景助手 | 基于大模型 Function Calling：把自然语言转换成 10 个场景工具（查询、增删飞机、修改参数/航路点、视角预设/自定义相机、播放控制、调速）；支持对话历史、工具执行轨迹、错误反馈与「模型设置」弹窗 |
| 交互 | 三维视图：左键旋转、滚轮缩放、中键平移；点击工具栏/菜单可显隐面板、重置布局；状态栏显示当前鼠标操作提示 |

### 启动后界面

- **右侧 · 控制面板**：播放 / 暂停 / 继续 / 复位；调速滑杆与右侧精确倍率输入框（双向同步，超出 0.25~4.00 自动限制到边界）；4 个视角预设按钮（无飞机时「飞机跟随」禁用）。
- **左侧 · 飞机与航线**：飞机列表（可全部删除，删空后可再添加）、添加/删除飞机；飞行速度、巡航高度；航路点表格（表头与下方标注合法范围：纬度 -85~85°N、经度 -180~180°E，北纬 / 东经为正；双击编辑、增删行）；航迹开关；应用参数 / 恢复默认；错误校验提示。
- **底部 · 对象信息 / 状态**：顶部「当前对象」下拉（飞机 #N / 太阳 / 地球 / 月球，无飞机时不出现飞机项）；显示对象类型、运行状态、当前视角、仿真时间 / 倍率、飞机数量、经纬度、航向、高度、速度、周期、航路点；查看天体时显示半径、轨道半径、公转/自转周期、倾角、相位、距日距离与实时世界坐标；自定义视角时显示「视线锁定 月球→地球」等参数。
- **右下 · 场景助手**：自然语言输入框、发送/清空、对话区、服务状态提示条、模型设置按钮（可随时更换模型名称与 API Key）。
- **顶部工具栏**：播放 / 暂停 / 继续 / 复位 + 4 个面板开关（顺序：控制面板、飞机与航线、对象信息/状态、场景助手）；「视图」菜单提供相同开关与「重置面板布局」。

---

## 三、目录结构

```text
.
├─ OSG_Qt.pro                      qmake 总工程（SUBDIRS: src + OSG_Qt_sub）
├─ ads.pri                         ADS 链接配置（debug/release 库名）
├─ deploy_runtime.bat              构建后自动部署 OSG DLL / 插件 / 资源 / 配置到输出目录（只复制 scene_assistant.json，不含密钥）
├─ assets/                         场景资源
│   ├─ cessna.osg                  飞机模型
│   ├─ earth.jpg / moon_nasa_2k.jpg / sun.jpg / stars_space.png   贴图
├─ config/
│   └─ scene_assistant.json        场景助手配置（模型接口地址、模型名、超时等；不含密钥）
├─ scripts/
│   └─ gen_stars.py                程序化生成星空贴图的 Python 脚本（仅用标准库，不影响已有贴图）
├─ src/                            Qt Advanced Docking System 源码（第三方，随工程一起编译成 qtadvanceddocking.dll）
├─ osg_bridge/                     OSG 场景桥接层（MSVC 编译为纯 C 接口 DLL）
│   ├─ osg_bridge.h / .cpp         场景、飞机机群、相机、桥接接口实现
│   ├─ osg_bridge.def              DLL 导出符号表
│   ├─ build_bridge.bat            MSVC 编译 + dlltool 生成 MinGW 导入库脚本
│   ├─ osg_bridge.dll              预编译桥接 DLL（Windows x64 Release）
│   └─ libosg_bridge.a             预编译 MinGW 导入库（供 Qt 工程链接）
├─ OSG_Qt_sub/                     Qt 应用程序源码
│   ├─ mainwindow.*                主窗口、ADS 面板装配、菜单/工具栏/状态栏、布局保存
│   ├─ osgviewwidget.*             三维视图宿主控件 + OSG 桥接调用封装
│   ├─ controlpanel.*              播放控制、调速、视角预设按钮
│   ├─ aircraftparamspanel.*       飞机列表、参数、航路点表格、航迹开关
│   ├─ infopanel.*                 对象信息 / 状态面板
│   ├─ sceneassistantclient.*      模型接口 HTTP 客户端（OpenAI 兼容 /chat/completions）
│   ├─ sceneassistanttools.*       工具定义、参数解析校验与场景执行
│   ├─ sceneassistantpanel.*       场景助手对话面板
│   └─ mainwindow.ui / main.cpp
└─ run/                            可独立运行的 Windows x64 程序（已部署全部依赖）
    ├─ OSG_Qt_sub.exe              Release 主程序
    ├─ Qt6*.dll、platforms/、tls/、styles/、imageformats/ 等   Qt 运行库与插件
    ├─ osg161-*.dll、osgPlugins-3.6.5/、ot21-*.dll、zlib.dll、libpng16.dll   OSG 运行库与插件
    ├─ osg_bridge.dll、qtadvanceddocking.dll
    ├─ libgcc_s_seh-1.dll、libstdc++-6.dll、libwinpthread-1.dll   MinGW 运行库
    ├─ msvcp140.dll、vcruntime140.dll、vcruntime140_1.dll          MSVC 运行库（OSG 与桥接 DLL 所需）
    ├─ assets/                     模型与贴图
    ├─ config/scene_assistant.json 场景助手配置（不含密钥）
    └─ 启动说明.txt
```

---

## 四、构建说明（Windows）

### 4.1 环境要求

| 组件 | 版本 / 说明 |
|---|---|
| Qt | 6.12.1 MinGW 64-bit（`qmake`、`mingw32-make`；开发时使用 Qt 6.12.1 + MinGW 15.1.0 64-bit） |
| Qt Advanced Docking System | 源码已在 `src/` 中，随工程编译为 `qtadvanceddocking.dll`，无需单独安装 |
| OpenSceneGraph | 3.6.5，**MSVC x64 Release** 构建（头文件 + 库 + `bin/` 下 DLL、`osgPlugins-3.6.5`） |
| 第三方依赖 | OSG 的 3rd Party（`zlib.dll`、`libpng16.dll`） |
| Visual Studio | VS 2022 MSVC 工具链（仅用于重新编译 `osg_bridge.dll`，因为 OSG 是 MSVC ABI，而 Qt 程序是 MinGW ABI，中间用纯 C 桥接 DLL 隔离） |
| dlltool | MinGW 自带（Qt 工具链中的 `dlltool.exe`），用于生成 `libosg_bridge.a` |

> 说明：Qt 与 OSG 的 ABI 不同（MinGW vs MSVC），所以采用「MSVC 编译 `osg_bridge.dll` 暴露纯 C 接口 → MinGW 程序通过导入库调用」的方案。若只需构建 Qt 应用，使用仓库里已提供的 `osg_bridge.dll` 与 `libosg_bridge.a` 即可，不必重新编译桥接层。

### 4.2 一键方式（Qt Creator）

1. 用 Qt Creator 打开根目录的 `OSG_Qt.pro`，选择 **Desktop Qt 6.12.1 MinGW 64-bit** 套件。
2. 直接点击「构建」：
   - 先构建 `src` 生成 `lib/qtadvanceddocking.dll` + `lib/libqtadvanceddocking.a`；
   - 再构建 `OSG_Qt_sub` 生成 `lib/OSG_Qt_sub.exe`；
   - 构建结束自动执行 `deploy_runtime.bat`，把 `osg_bridge.dll`、OSG DLL、`osgPlugins-3.6.5/`、`assets/`、`config/` 复制到 `lib/` 输出目录。
3. 直接运行 `lib/OSG_Qt_sub.exe`（Qt Creator 运行时已把 Qt 的 bin 目录加入 `PATH`，能加载 Qt DLL）。
   若要脱离 Qt 环境独立运行，再执行一次 `windeployqt`（见 4.4）。

### 4.3 命令行方式

在仓库根目录打开「Qt 6.12.1 MinGW 64-bit」命令行（确保 `qmake`、`mingw32-make`、Qt `bin` 在 `PATH` 中）：

```bat
mkdir build
cd build
qmake ..\OSG_Qt.pro -spec win32-g++ CONFIG+=release
mingw32-make -j8
```

构建产物在 `build\lib\`：`OSG_Qt_sub.exe`、`qtadvanceddocking.dll`、`osg_bridge.dll`、OSG DLL 与插件、`assets\`、`config\`。

如果 OSG / MSVC / dlltool 不在开发机默认路径，可在执行前设置环境变量（`deploy_runtime.bat` 会读取）：

```bat
set OSG_BIN=<OSG 的 bin 目录，例如 D:\OpenSceneGraph\bin>
set OSG_PLUGINS=<osgPlugins-3.6.5 目录>
set OSG_THIRD_BIN=<zlib.dll / libpng16.dll 所在目录>
```

如需重新编译桥接 DLL：

```bat
cd osg_bridge
set OSG_ROOT=<OSG 根目录（包含 include 与 lib）>
set VCVARS=<vcvars64.bat 路径，例如 C:\Program Files\Microsoft Visual Studio\2022\Community\VC\Auxiliary\Build\vcvars64.bat>
set DLLTOOL=<Qt 的 dlltool.exe 路径>
build_bridge.bat
```

成功后会生成 `osg_bridge\osg_bridge.dll` 与 `osg_bridge\libosg_bridge.a`，再重新构建 Qt 工程即可。

> 脚本中的默认路径来自原开发机（`D:\Work\OSG\bulid` 等），仅作为缺省值；移植到其他机器时通过上面的环境变量覆盖，或直接修改 `deploy_runtime.bat` / `osg_bridge\build_bridge.bat`。

### 4.4 部署成独立运行目录（生成 `run/`）

1. 先按 4.3 构建 Release 版（或 Qt Creator 切换 Release 套件）。
2. 在 Qt 命令行中执行：

```bat
windeployqt --release --no-translations --no-system-d3d-compiler --no-opengl-sw --compiler-runtime build\lib\OSG_Qt_sub.exe
```

`windeployqt` 会复制 Qt DLL、平台插件、TLS/图片/样式插件与 MinGW 运行时。随后删除输出目录中的 `libqtadvanceddocking.a`、`*.pdb`、`*.exp` 等构建中间文件即可得到独立运行目录。

本仓库的 `run/` 就是按以上步骤部署好的 Windows x64 运行目录，并通过「仅保留系统 `PATH`」启动验证通过。

---

## 五、场景助手配置（不含密钥）

配置文件：`config/scene_assistant.json`（源码根目录与 `run/config/` 各一份）。

| 字段 | 说明 |
|---|---|
| `api_base_url` | OpenAI 兼容接口地址；默认 `https://cn-beijing.maas.qianwenaiapi.com/compatible-mode/v1`（需与 API Key 所属地域一致） |
| `model` | 模型名称，默认 `qwen4-max`；需支持函数调用（tools） |
| `api_key_env` | 优先读取的环境变量名，默认 `DASHSCOPE_API_KEY` |
| `api_key_file` | 密钥文件（相对配置文件目录），默认 `scene_assistant_key.txt` |
| `max_tool_rounds` | 单条指令最多工具调用轮数，默认 5（1~10） |
| `request_timeout_ms` | 请求超时（毫秒），默认 60000 |
| `enable_thinking` | 是否开启思考模式，默认 `false`（更省 token、响应更快） |

**配置 API Key 的两种方式**

1. **界面方式（推荐）**：运行程序 → 右下角「场景助手」→ 右上角「模型设置」→ 输入模型名称与 API Key → 保存（立即生效，无需重启）。API Key 会写入 `config/scene_assistant_key.txt`。
2. **手工方式**：在 `config/`（或 `run/config/`）下新建 `scene_assistant_key.txt`，仅写入 API Key 文本；或设置系统环境变量 `DASHSCOPE_API_KEY`。

> **安全提醒**：仓库**不包含任何 API Key**。`config/scene_assistant_key.txt` 与 `run/config/scene_assistant_key.txt` 已被 `.gitignore` 忽略；请勿把它们提交到 GitHub。若使用了模型设置弹窗，提交前请确认 `git status` 中没有这两个文件。
> 构建脚本 `deploy_runtime.bat` 只会把 `scene_assistant.json` 复制到输出目录，不会把你本地的密钥文件带进 `build/`。

---

## 六、使用提示

- 三维视图操作：**左键旋转 · 滚轮缩放 · 中键平移**；一旦手动操作视图，当前视角预设/自定义相机自动解除为自由视角。
- 飞机与航线面板：1 个航路点 = 绕该纬度圈向东循环；2 个及以上 = 按顺序沿大圆航线闭环飞行。改速度/高度保持当前位置连续；改航路点后从新航线首点重新出发。
  - 航路点合法范围：纬度 **-85° ~ 85°**（北纬为正）、经度 **-180° ~ 180°**（东经为正），界面表头与表格下方均有标注；超出范围应用时会被拒绝并提示。
  - 飞机可全部删除：删空后「飞机跟随」按钮禁用，若正处在飞机跟随视角会自动回到「日地月整体」；之后点「添加飞机」可随时加回，编号取当前未占用的最小编号（如删空后从 #1 开始，有空号则复用空号）。
  - 「对象信息 / 状态」面板顶部的「当前对象」下拉只切换查看对象（当前飞机 / 太阳 / 地球 / 月球），不会改变场景运行、相机或飞机状态；无飞机时不出现飞机项。
  - 调速：拖动滑杆即时生效；也可在右侧输入框键入精确倍率（0.25× ~ 4.00×，两位小数），回车或移开焦点生效，超出范围自动限制到边界，滑杆会同步到对应位置。
- 视角：
  - 固定预设：日地月整体 / 地月系统 / 地球近景 / 飞机跟随；
  - 场景助手可调用通用参数化相机，例如「跟随月球视角」「锁定月球到地球的连线方向并让地球在画面中的位置固定，同时能看到月球和地球」「用固定机位看月球」「把镜头绕当前飞机拉远到 2 倍距离」；
  - 锁定连线时方位角 0° 表示相机位于目标背向参考天体一侧（镜头沿目标→参考天体看），180° 表示相机位于目标与参考天体之间；当前示意比例下建议距离 8~15 才能同时看清月球和地球。
- 示例指令：
  - 「查询当前状态」
  - 「添加一架速度 0.8、高度 0.3 的飞机，航路点 (30,90) 和 (0,120)」
  - 「把 2 号飞机的速度改成 1.2，切换到飞机跟随视角并开始播放」
  - 「把时间倍率调到 2.0」
  - 「跟随月球并锁定月球→地球连线方向」

---

## 七、说明与限制

- 场景比例是**示意比例**（太阳/地球/月球/飞机尺寸与轨道并非 1:1 现实比例，详见开发记录），便于同屏观察与交互。
- API Key 与模型服务不随仓库分发；额度不足、网络或服务异常时界面底部提示条与对话区会给出中文提示，不会自动重试。
- 模型名称与接口地址可在「模型设置」中修改；若平台调整接口/模型，请以实际可用服务为准。
- 第三方组件版权归各自作者所有：Qt Advanced Docking System（MIT）、OpenSceneGraph（OSGPL）、场景模型与贴图来自 OSG 示例与公开素材，仅用于教学/演示用途。
- 本仓库仅验证于 Windows 10/11 x64；Linux/macOS 需自行调整 OSG 桥接 DLL 与部署脚本。
