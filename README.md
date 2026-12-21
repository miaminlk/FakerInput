# FakerInput

0.1.6.1 提供 Windows x64 客户端 `FakerInputClient.dll`，供不同项目创建连接、发送键鼠事件和关闭连接。每个连接独立维护按键和鼠标按钮，关闭时驱动保留其他连接仍按住的键。

在准备好 Visual C++、Windows SDK 和 WDK 的开发机运行 `pwsh -File .\tools\build_release.ps1`，从 `dist` 取出 ZIP。使用提取版 WDK 时先设置 `WDKContentRoot`。已有对应驱动时也可以单独运行 `tools/build_client.ps1` 编译客户端。构建步骤只生成文件。

完整解压后，在目标机管理员命令行运行 `install.cmd`。用 `status.cmd` 检查，`rollback.cmd` 回到上一版，`uninstall.cmd` 卸载。本地证书信任、调用接口、C 和 AHK 示例及 Python 用法见 [客户端使用说明](docs/client.md)。首次安装没有回退副本。

- [0.1.6.1 安装维护、接口与隔离测试](docs/client-validation.md)

- [源码审核](docs/source-review.md)
- [0.1.2 审核修复、安装验证与已知限制](docs/fixes-0.1.2.md)
- [0.1.3 过滤器机制、构建、实测与未定位故障](docs/filter-0.1.3.md)
- [0.1.4.1 自编译 UMDF 安装、松键与双屏定位](docs/umdf-0.1.4.md)
- [0.1.5.0 多连接状态、退出清理与实测](docs/multi-client-0.1.5.md)
