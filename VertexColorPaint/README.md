# Vertex Color Paint · 顶点色绘制

> [!IMPORTANT]
> **Plugin source · 插件源码**
> Build before installing. 此目录不含预编译 DLL，需要先编译。

**[Download the full ZIP / 下载完整源码包](https://github.com/YVI-Industries/VertexColorPaint/archive/refs/heads/main.zip)** · [Install](../docs/GUIDE.md#install) · [安装说明](../docs/GUIDE.zh-CN.md#安装插件)

For a Win64 Blueprint project, extract the whole repository. With the Visual Studio 2022 C++ game tools installed, run [Build-Win64.cmd](../Build-Win64.cmd) one level up. Enter the UE installation folder containing `Engine`. Copy the **generated** `Build-…/VertexColorPaint` folder into your project's `Plugins` after `SUCCESS`.

Win64 纯蓝图工程请完整解压仓库，装好 Visual Studio 2022 的 C++ 游戏开发工具后，双击上一级的 [Build-Win64.cmd](../Build-Win64.cmd)。输入包含 `Engine` 的 UE 安装目录。看到 `SUCCESS` 后，把**新生成的** `Build-…/VertexColorPaint` 文件夹复制到工程的 `Plugins` 中。

**C++ projects / C++ 工程** · You can also copy this source folder into `Plugins` and build your project's **Development Editor / Win64** target. 也可以把此源码目录复制进 `Plugins`，随工程一起编译。只安装一份。
