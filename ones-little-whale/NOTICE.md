# 来源与分发范围

这是面向 AlphaPi One S 的个人改版，与硬件厂商、剑桥英语及语音和节目平台均无官方合作关系。

## 基础工程

- 基线为 [zhaohui384/AlphaPi-OneS-Desktop](https://github.com/zhaohui384/AlphaPi-OneS-Desktop/tree/03153dde21ccc87602ee42fa4e9982d3a5a3323e)。构建脚本从原仓库下载其发布的源码包。组装后请保留原项目的 LICENSE、THIRD_PARTY_NOTICES.md 和组件许可。
- 语音部分源自 [78/xiaozhi-esp32](https://github.com/78/xiaozhi-esp32)，见 [上游 MIT 声明](UPSTREAM-MIT.txt)。
- 原工程说明中提到，部分音频、屏幕与电台驱动沿用或参考 AlphaPi-Radio 资料，独立许可尚未确认。这里提供新增源码和相对原包的行级修改，不附完整上游驱动、整机转储或预编译固件。使用者应自行查看这些资料的分发条件。

## 字体、词汇与美术

- 页面使用 Noto Sans SC 的字形数据，见 [SIL Open Font License 1.1](NotoSansSC-OFL.txt)。
- 词汇参考 [KyleBing/english-vocabulary](https://github.com/KyleBing/english-vocabulary)，经筛选、释义调整及双语搭配补充。保留 [BSD 3-Clause 声明](vocabulary-license.txt)。
- 英语分组参考剑桥英语的 [A2 Key 词表](https://www.cambridgeenglish.org/Images/506886-a2-key-2020-vocabulary-list.pdf) 和 [少儿英语词表](https://www.cambridgeenglish.org/Images/506166-starters-movers-flyers-word-list-2025.pdf)。分组依据词头拼写，未收录全部词义和短语。没有打包原 PDF。
- 小鲸的蓝发女仆形象参考网络流传的鲸鱼女仆造型，聊天表情由 AI 辅助制作并适配小屏。与 DeepSeek 无官方关联。未附网络参考原图。
- 播客目录仅提供网络节目的索引，未包含任何节目音频。

上游 MIT 声明仅适用于相应上游代码。不同来源的素材、程序和词汇各自保留原有权利。此版本未对整个项目另行指定统一许可。
