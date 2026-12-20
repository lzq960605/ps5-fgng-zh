# FGNG 1.0.0 · LSFG 4.0 简体中文专用版

适用于 GTA VI 01.002.001、PS5 和 PS5 Pro。游戏输出需设为 3840 × 2160。中文界面包含 48 个游戏菜单项、画质页和 76 项网页设置。

1. 从[上游发行页](https://github.com/Swordpdf/ps5-fgng/releases)获取 fgng-lsfg4-kit-2.tar.xz，使用自己的 Steam 版 Lossless Scaling 3.3.0.0 按[上游教程](https://github.com/Swordpdf/ps5-fgng/blob/lsfg4/docs/LSFG4.md)制作个人资源包。默认光流比例为 50%。
2. 在游戏启动前将资源包放到主机的 `/data/ps5-fg-ng/lsfg4.ngp`。DLL 和资源包仅供个人使用。
3. 加载本页的 LSFG4 专用 ELF，进入“FGNG 设置 → 插帧算法”，选择“LSFG4 / MOTION”。资源包缺失时使用 MOTION。还可切换至 FSR3。
4. 进入游戏世界后，在 `/data/ps5-fg-ng/status.txt` 中查看 `lsfg4=state 3`，表示 LSFG4 正在运行。

[构建记录](https://github.com/lzq960605/ps5-fgng-zh/actions/runs/50656270390) · [上游项目](https://github.com/Swordpdf/ps5-fgng/tree/lsfg4) · [标准版](https://github.com/lzq960605/ps5-fgng-zh/releases/tag/v1.0.0-zh-CN)

中文 ELF 已通过文件及内嵌页面检查，主机显示与性能待实测。感谢 bsk193、Sword 和上游贡献者。
