# EdgeUpdater Mini

macOS Apple Silicon，已在 Microsoft Edge 148.0.3967.96 上验证。自制组件固定报告 999.0.0.0，关于页显示由组织管理更新。不会自动安装 Edge 安全更新，需要手动维护浏览器版本。

## 安装

先安装 Edge 稳定版到 /Applications，保持退出。解压 dist/EdgeUpdater-Setup.zip，运行 Install.command。脚本会清空当前用户的 Microsoft/EdgeUpdater 目录并复用 Edge 内置 launcher。请勿用 sudo。

## 构建记录

src 是 Chromium 148.0.7778.96 的局部源码覆盖层。将其合并到同名 Chromium 源码目录，准备 Xcode、Python 3、Rust 1.95.0（rust/）、GN（gn-src/out/gn）及 Ninja（./ninja）。依次运行 ./regen 和 ./make-mini，再运行 python3 src/mini/regression.py。构建工具链、完整 Chromium 依赖和本机缓存未归档，未验证全新环境重建。

dist 内含正式程序 EdgeUpdater、独立测试服务 mini_test_server、测试客户端 mini_client 和安装文件。回归脚本使用隔离测试服务。
