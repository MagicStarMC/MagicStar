# 像素图标

仓库里的像素图标采用 16×16 的整数像素网格，使用 shape-rendering="crispEdges" 保持放大后边缘清晰。图标不带背景，适合 README、发布页和本地工具界面。

| 图标 | 文件 | 用途 |
| --- | --- | --- |
| ![MagicStar 像素星](../assets/icons/magicstar-pixel-star.svg) | assets/icons/magicstar-pixel-star.svg | 项目标记 |
| ![MagicStar 像素网络](../assets/icons/magicstar-pixel-network.svg) | assets/icons/magicstar-pixel-network.svg | 多客户端连接到同一服务端 |
| ![MagicStar 像素地形](../assets/icons/magicstar-pixel-terrain.svg) | assets/icons/magicstar-pixel-terrain.svg | 地形和协议转换 |

## 设计约定

- 金色 #f8d15a 和浅黄色 #fff0a6 表示 MagicStar 的核心路径。
- 深森林绿 #0b2d2e 用作轮廓，青绿色用于网络和地形状态。
- 图标不内置文字，避免在小尺寸下产生模糊。
- SVG 是源文件，发布包不依赖这些 README 资源。

生成新的图标时，请保持整数坐标、透明背景和有限色板。
