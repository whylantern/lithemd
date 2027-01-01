# 格式实现说明

LitheMD 的阅读器部分不依赖 .NET、Office、Adobe 或浏览器。下面记录每种格式的实现方式，以及可参考的开源方案。

## Markdown

- 块级与行内解析使用 [md4c](https://github.com/mity/md4c) 0.6.0（CommonMark + GFM 扩展），`src/markdown.cpp` 将 md4c 事件映射为 LitheMD 的 `Document` 模型。
- 在 md4c 基础上保留/适配：表格、脚注、GitHub Alerts、emoji 短码、`==高亮==`、`^上标^`、`~下标~`、删除线、行内/独立 LaTeX（含旧式 `\(...\)`、`\[...\]` 兼容）以及代码高亮。
- 代码高亮按语言选择关键字/类型集合，输出 DirectWrite 彩色 run。
- 数学公式排版见下节；参考实现：
  - [cmark](https://github.com/commonmark/cmark) / [cmark-gfm](https://github.com/github/cmark-gfm)
  - [KaTeX](https://katex.org/) / [MathJax](https://www.mathjax.org/)（公式语法的兼容性参考）

## LaTeX

`src/latex.cpp` 是一个轻量 math layout 引擎：

- 解析 `\frac`、`\sqrt`、上下标、`\left...\right`、矩阵环境、`\text`、重音符号等。
- 用 DirectWrite 测量 Cambria Math 文本，用 Direct2D 路径绘制分数线、根号、括号和矩阵。
- 行内公式通过 `IDWriteInlineObject` 嵌入普通文本布局，让 DirectWrite 负责换行和基线。
- 未知命令降级为普通文本；不加载远程字体，也不依赖 MathJax。

## DOCX

直接读取 OOXML：

1. `vendor/miniz.c` 解 ZIP；
2. `src/xml.cpp` 使用 `vendor/pugixml`（1.16）解析 XML，并转换为现有 `XmlNode` 宽字符模型，用于 `word/document.xml`、`styles.xml`、`numbering.xml`、`xl/workbook.xml` 和关系文件；
3. 还原标题、段落、粗体/斜体/下划线/删除线、行内代码、列表编号、引用、超链接、表格、图片；
4. 图片通过 `word/_rels/document.xml.rels` 的 rId 找到 `word/media/*`。

不依赖 Open XML SDK。可参考：

- [Open XML SDK](https://github.com/dotnet/Open-XML-SDK)
- [python-docx](https://github.com/python-openxml/python-docx)
- [Apache POI XWPF](https://poi.apache.org/components/document/)

## XLSX

同样通过 ZIP + XML：

- `xl/workbook.xml` 获取工作表名称和 rId；
- `xl/_rels/workbook.xml.rels` 解析工作表路径；
- `xl/sharedStrings.xml` 处理共享字符串；
- 解析 `sheetData/row/c`，支持 `t="s"`、`inlineStr`、数值、布尔和公式缓存值；
- 表格复用 CSV 的 grid 视图，支持多工作表标签。

## DOC（Word 97）

- `src/ole.cpp` 读取 OLE Compound File（FAT、MiniFAT、目录项、流）。
- `src/legacy.cpp` 读取 `WordDocument` 和 `1Table`/`0Table`，解析 FIB 与 CLX 片段表。
- 处理压缩/UTF-16 片段、字段指令、段落标记、单元格标记。
- 这是**兼容读取模式**：只提取正文，不还原原始分页、字体、图片和复杂样式。
- 可参考：
  - [Apache POI HWPF](https://poi.apache.org/components/document/)
  - [antiword](https://www.winfield.demon.nl/)
  - [LibreOffice](https://www.libreoffice.org/) 的 Word 97 导入实现

## XLS（Excel 97）

- 读取 `Workbook`/`Book` 流；
- 解析 BOUNDSHEET、SST/CONTINUE、LABELSST、LABEL、NUMBER、RK、MULRK、FORMULA、BOOLERR 等 BIFF8 记录；
- 处理共享字符串跨 CONTINUE 的边界标志；
- 只读值视图，不计算公式、不保留格式。
- 可参考：[Apache POI HSSF](https://poi.apache.org/components/spreadsheet/)。

## PDF

- 使用 [PDFium](https://pdfium.googlesource.com/pdfium/)（BSD 3-Clause）作为渲染引擎。
- `vendor/pdfium/pdfium.dll` 以 RCDATA 资源嵌入 exe；首次打开 PDF 时解压到 `%LOCALAPPDATA%\lithemd\pdfium-8152.dll`，然后用 `LoadLibrary` + `GetProcAddress` 动态加载。也支持把 `pdfium.dll` 放在 exe 同目录。
- 提供通用 `PagedDocument` 分页接口（`src/core/paged_document.h`）：页数、页面尺寸、已有文本层字形、按目标宽度栅格化；PDF 只是该接口的实现之一。
- `src/core/text_search.*` 在已有文本层上做忽略空白、大小写折叠的全文查找，支持跨行、跨列和跨页定位到命中页与字形范围；扫描件/无文本层页面返回空结果，不做 OCR。
- 页面支持适合宽度/适合高度/整页/双页预设、页码跳转和按页独立笔迹；笔迹坐标随页面缩放等比映射。
- 这样不需要 Adobe Reader、Edge/WebView2、.NET，也不需要把 PDF 上传到任何地方。
- 其他可选开源引擎：
  - [PDFium](https://pdfium.googlesource.com/pdfium/)（BSD，本项目采用）
  - [MuPDF](https://mupdf.com/)（AGPL/商业）
  - [Poppler](https://poppler.freedesktop.org/)（GPL）

## 文件编码

`src/common.cpp` 的编码识别/解码：

1. UTF-8 BOM / UTF-16 BOM / UTF-32 BOM；
2. 无 BOM UTF-16 零字节启发式；
3. 严格 UTF-8 校验；
4. 常用多字节编码识别（GB18030/GBK、Big5、Shift-JIS、EUC-KR 等）及常用字频率评分；
5. Windows-125x、Latin-1 兜底与手动切换。

编辑保存时通过 `EditSession` 保持原编码、BOM 和 CRLF/LF/CR，并通过 `SaveFileAtomic` 原子写回。

## 为什么不用 WebView2 / Electron

两者都会引入额外的运行时、较大的安装体积和潜在的网络/自动更新行为。LitheMD 的目标是离线、单文件、启动快，因此窗口、排版和交互都用原生 Win32 + Direct2D 完成。
