# Simple ATE

Windows 初始工作台用于编辑一个固定的 DC-DC 测试模板，在两个虚拟工位上运行、调试和查看本地结果。首次启动会在指定目录创建工程。当前没有物理设备访问、程序包发布或独立 Runner。

## 本地构建

在 x64 开发者 PowerShell 中使用支持 C++23 的 MSVC、CMake 3.24 以上版本和 Ninja。准备带 NativeGui、test_engine、test_results 和 SQLite 支持的 libsimple 安装包，以及 nlohmann_json 3.12。构建仅使用公开 SDK。

- `LIBSIMPLE_SDK` 指向安装前缀。
- `ATE_PREFIXES` 为依赖包的安装前缀列表，含 nlohmann_json 和 SDK 的依赖。
- `ATE_DLL_DIRS` 为运行时 DLL 的额外搜索目录列表，包含 SQLite 等依赖。多个路径使用分号分隔。

```powershell
cmake -S . -B build-win -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_CXX_COMPILER=cl `
  "-Dlibsimple_DIR=$env:LIBSIMPLE_SDK/lib/cmake/libsimple" `
  "-DCMAKE_PREFIX_PATH=$env:ATE_PREFIXES" "-DATE_RUNTIME_DIRS=$env:ATE_DLL_DIRS"
cmake --build build-win
ctest --test-dir build-win --output-on-failure
.\build-win\simple-ate.exe --project .\build-win\demo
```

## 第一次运行

1. 选择「运行双工位」。默认 2 A、12 V ± 0.60 V。工位 A 带载平均值为 11.80 V，工位 B 模拟压降偏大，11.30 V 超限。两者都应完成两项测量并确认清理。
2. 打开「虚拟台架」，将 B 改为「读取超时」，按 Ctrl+S 保存。再运行，B 保留空载结果，带载显示空值，完成数为 1/2。
3. 选择「断点调试」。工位 A 在带载测量前暂停，状态栏显示本次参数。可单步、继续或请求整批停止。等待执行结束，再查看记录中的最终状态。
4. 在「测试流程」调整电流或容差。Ctrl+Z、Ctrl+Y 撤销或重做，Ctrl+W 关闭当前文档。保存修改后再运行。可向下拆分文档，拖动页签重新合并。

不指定 `--project` 时使用当前目录的 `ate-project`。加 `--dark` 使用深色主题。单个工程由一个 Studio 进程打开。流程与台架分别写入 `sequence.json` 和 `bench.json`，正常退出时保存 `workspace.json`。本地 `history.db` 保存运行记录，界面显示最近六条工位记录。

## Windows 实窗回归

使用安装包内的自动化模块和工具。Python 环境需要 Pillow 和 pywin32。在有可用桌面的会话中运行以下命令，脚本使用独立工程并按主题保存截图和日志。自动化端点仅在显式传入 `--automation` 时启用。

```powershell
$env:PYTHONPATH = "$env:LIBSIMPLE_SDK/share/libsimple/automation"
python -B tests/studio_windows.py build-win/simple-ate.exe `
  "$env:LIBSIMPLE_SDK/bin/simple-native-devtools.exe" build-win/ui
```

参见[验证记录](docs/reviews/m1-windows.md)、[开发计划](docs/development-plan.md)、[后续事项](docs/todo.md)与[需求及设计](docs/README.md)。后续先建立 libsimple 共享 SDK 消费与 Linux 基线，再按工作包设计、独立评审和实施；上述 Windows 命令仍仅表示已有原型的复跑方式。
