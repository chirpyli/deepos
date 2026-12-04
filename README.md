# DeepOS

操作系统学习笔记，聚焦 Linux 0.11 内核源码分析与注释。网站由 `content/` 目录下的 Markdown 自动生成，日常只需编辑文档。

站点：<https://chirpyli.github.io/deepos/>

## 目录结构

```text
content/          文章源文件（日常只需编辑这里）
  linux0.11/      Linux 0.11 内核专题
  assets/         文章图片，构建时复制到站点 assets/content/
linux-0.11/       Linux 0.11 内核源码
website/          网站生成相关代码
  tools/          静态站点生成器
  templates/      站点页面模板与样式
  requirements.txt
  docs/           构建产物（自动生成，已加入 .gitignore）
```

## 写文章

在 `content/` 下新增 Markdown 文件即可，支持任意层级子目录；一级目录名作为文章专题。构建程序会自动补全 frontmatter：标题取首个标题，摘要取首个正文段落，专题取一级目录名，URL 取文件名转换后的 slug。

如需显式固化元数据，运行：

```bash
python3 website/tools/build_site.py --write-meta
```

可选的 frontmatter 字段：

| 字段 | 作用 | 默认值 |
| --- | --- | --- |
| `title` | 文章标题 | 首个 Markdown 标题 |
| `slug` | 页面 URL，须为小写英文与连字符 | 文件名转换后的 slug |
| `description` | 首页卡片摘要 | 首个正文段落 |
| `category` | 所属专题 | 一级目录名 |
| `order` | 同专题内的排序，越小越靠前 | `100` |
| `tags` | 标签列表 | 空 |
| `draft` | `true` 时不生成页面 | `false` |

示例：

```yaml
---
title: "Linux 0.11 引导过程"
slug: linux-011-boot-process
description: "从 BIOS 到 main() 的启动链路"
category: linux0.11
order: 10
tags: [boot, protected-mode]
draft: false
---
```

支持 GitHub 风格代码块（语言标识需正确）、表格、`==高亮==` 和 Mermaid 流程图。图片放在 `content/assets/`，文章中使用相对路径引用，例如 `![架构图](../assets/linux0.11/boot-flow.png)`。

## 本地预览

```bash
python3 -m venv .venv
source .venv/bin/activate
pip install -r website/requirements.txt
python3 website/tools/build_site.py
python3 -m http.server 8000 --directory website/docs
```

浏览器打开 <http://localhost:8000/>。

## 发布

推送到 `master` 分支后，GitHub Actions 会自动构建并发布到 GitHub Pages。首次需要在仓库 `Settings → Pages → Build and deployment` 中将 Source 设置为 `GitHub Actions`。

## 学习资料

- 旧版本的 Linux：<https://www.kernel.org/pub/linux/kernel/Historic/old-versions/>
- Linux 内核 v0.11 完全注释：`Linux内核v0.11完全注释.pdf`