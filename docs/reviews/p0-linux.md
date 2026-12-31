# P0 Linux 共享 SDK 与基线验证

[设计](p0-linux-design.md) · [开发计划](../development-plan.md) · [后续事项](../todo.md)

2026-12-31，Linux x86-64、GCC 16.2.1、Release。运行库以 libsimple `6dd8a73b` 为基线，构建入口及工作区状态另记入 SDK 的 `sdk-build.json`。保留当前用户尚未提交的 Authority 文档与图；没有修改第三方依赖。ATE 仍是 M1 固定模板，本轮不实施 M2。

验收后的主库变更分别提交为 `45dcbf25`（Dock 槽位）、`aa44c209`（工作台 GCC 初始化顺序）和 `01f6c64b`（共享 SDK 入口及指南）。这些提交收录本轮已验证的源码，不将原先 dirty 构建追记为干净构建。

后续为最新版Studio在同一共享SDK启用原生助手、Markdown、Crypto和Python；不新增下游专用主库构建。主库附件及统一导出更新后，ATE核心7/7再次通过，记录在 `build-linux/attachments-sdk-regression.log`。这只证明现有ATE消费回归，不改变M2未实施状态，也不把Studio附件能力记为ATE交付。

## 设计与清理

独立设计评审通过后实施。按用户要求先清理 libsimple 构建，再建立共享 SDK，最后验证 Linux 基线。清理前检查进程工作目录和映射、消费者缓存及驱动运行依赖；未发现正在使用目标库文件的业务进程。保留 Studio 缓存仍引用的旧 Wayland 输入驱动，其依赖仅为系统库。

第一轮删除 6,415 个确认可再生的编译产物，约 13.13 GiB，及 12 个指向已删产物的二进制链接。137 个无法确认用途的候选继续保留。另核对一套无消费者的旧 CEF 运行时副本，与保留的原始包逐文件 SHA-256 一致后删除 227 个文件，约 1.41 GiB。合计确认删除 6,642 个普通文件，约 14.54 GiB。以上为文件逻辑大小，不保证等于文件系统实际释放量。

日志、截图、像素输出、数据库、验证脚本、固定输入、源码备份和压缩备份保留；没有整目录删除混合验证资料。已处理目录增加 `P0-CLEANED.txt` 标明不可继续增量构建。逐文件清单和原配置位于 libsimple 忽略目录 `build-shared-sdk/evidence/p0`，不作为 Git 附件。

随后用户明确要求旧目录及其中资料也不再保留。再次检查未发现进程使用目标目录，且无 Git 跟踪文件后，删除全部 13 个旧 `build*` 目录，包括上述历史验证资料、未知候选及旧输入驱动；仅保留当前 `build-shared-sdk`，本轮 P0 证据仍在其中。此次文件系统空闲空间增加约 1.14 GiB（瞬时观测值）。旧消费者若仍缓存原驱动或 SDK 路径，需要重新配置，不能再使用已删除目录。

## 共享 SDK 与复跑入口

libsimple 提供 `tools/ci/build-linux-sdk.py`，复用公开 CMake 配置、构建和安装规则：

```sh
python3 -B tools/ci/build-linux-sdk.py --jobs 4
```

共享构建为 `build-shared-sdk/linux-release`，安装前缀为 `build-shared-sdk/installed/linux-release`。启用 NativeGui、GPU、SQLite、测试引擎/结果；保留主库其他默认组件，含 Lua。CEF、Python、Markdown 和助手未启用。SDK 元数据记录实际编译器、配置、组件及工作区状态。

ATE 使用 `LIBSIMPLE_SDK` 指向安装前缀，独立消费，不再次编译库源码：

```sh
cmake -S . -B build-linux/app -G Ninja -DCMAKE_BUILD_TYPE=Release \
  -Dlibsimple_DIR="$LIBSIMPLE_SDK/lib/cmake/libsimple"
cmake --build build-linux/app --parallel 2
ctest --test-dir build-linux/app --output-on-failure
PYTHONPATH="$LIBSIMPLE_SDK/share/libsimple/automation" python3 -B tests/studio_linux.py \
  build-linux/app/simple-ate "$LIBSIMPLE_SDK/bin/simple-native-devtools" build-linux/p0-ui
```

## 验证结果

设计评审、实现验证和独立执行评审均通过，P0 完成。证据保存在各仓库忽略的构建目录中。

| 检查           | 最终结果                                                        | 证据                                                                                              |
| ------------ | ----------------------------------------------------------- | ----------------------------------------------------------------------------------------------- |
| 共享 SDK 构建和安装 | 通过；GCC 16.2.1、Release，实际组件和 dirty 源码状态已记录                   | `build-shared-sdk/installed/linux-release/sdk-build.json`、`evidence/p0/sdk-final-reinstall.log` |
| ATE 消费安装 SDK | 核心测试 7/7 通过                                                 | ATE `build-linux/app/Testing/Temporary/LastTest.log`                                            |
| 第二个独立消费者     | `studio_workbench` 安装包合同测试 1/1 通过                           | SDK `evidence/p0/workbench-tests.log`                                                           |
| 主库定向回归       | test_engine 五项、NativeGui 属性、控件和 Dock 共 8/8 通过；控件集包含 317 个用例 | SDK `evidence/p0/library-tests.log`                                                             |
| Linux UI     | 私有 Xvfb 浅深主题均通过编辑、运行、调试、停止及重启恢复                             | ATE `build-linux/p0-ui-final2/run-1798707042942704177/result.json` 及应用帧                         |
| 清理与引用复核      | 删除 6,642 个确认无用文件，约 14.54 GiB；137 个用途不明候选及 Studio 仍引用的输入驱动保留 | SDK `evidence/p0/cleanup-manifest.json`                                                         |

独立消费者构建中修复了工作台示例四处 C++ 指定初始化成员顺序。定向回归发现 Dock `CanClose` 切换导致标题宽度变化及关闭图标残留，改为固定保留关闭槽位并请求重绘，公开文档同步此合同。`dock-close-test.log` 是修复前失败证据；`dock-close-fixed-test.log` 为修复后 2 个用例、91 个断言通过。最终判定依据是 `library-tests.log` 的 8/8，不使用历史失败日志代替最终结论。

独立执行评审核对了 SDK 元数据、下游消费、回归日志、清理清单及实际应用帧，结论为通过。SDK 基于已记录的 dirty 源码状态构建，不能仅以基线提交号复现全部输入。验收完成时尚未提交或推送，后续提交记录以 Git 历史为准。

## 平台与画面边界

UI 脚本自行启动独立 Xvfb，隔离 X11、Wayland 和用户配置环境。截图由 ATE 的自动化渲染接口返回，仅捕获应用帧，不读取用户桌面。已覆盖浅深主题、窄窗、运行、调试、保存关闭、拆分和重启恢复；实际查看了流程、结果和重开后的应用帧，未见布局裁切或文字不可读。验收边界仅为 Linux X11/Xvfb；Windows、Wayland 原生后端及真实仪器不属于本轮结果。Python、CEF、Markdown 和助手未启用，Lua 保留默认启用，不能据此认为后续 Python 后端已就绪。
