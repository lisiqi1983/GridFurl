# GridFurl

[![CI](https://github.com/lisiqi1983/GridFurl/actions/workflows/ci.yml/badge.svg?branch=main)](https://github.com/lisiqi1983/GridFurl/actions/workflows/ci.yml)
[![Release](https://img.shields.io/github/v/release/lisiqi1983/GridFurl?color=006d63)](https://github.com/lisiqi1983/GridFurl/releases)
[![License](https://img.shields.io/badge/license-Apache--2.0-blue.svg)](LICENSE)
[English](README.md)

**压缩 Float32 网格，按需读取其中一部分。** GridFurl 将一维、二维或三维数组按块存入 `.gfz` 文件。可以指定每个数值的最大绝对误差，也可以逐位无损保存。三档编码和两种精度模式共用一个解码器。

[**下载离线演示**](https://github.com/lisiqi1983/GridFurl/releases/download/v0.1.0/GridFurl-0.1.0.html) · [下载 v0.1.0](https://github.com/lisiqi1983/GridFurl/releases/tag/v0.1.0) · [使用指南](docs/usage.zh-CN.md) · [格式规范](docs/format.md) · [实测报告](docs/benchmarks.zh-CN.md) · [架构设计](https://lisiqi1983.github.io/GridFurl/architecture.html)

[![离线查看器展示合成山地气温、选定位置、文件大小和实测误差](docs/viewer.zh-CN.png)](https://github.com/lisiqi1983/GridFurl/releases/download/v0.1.0/GridFurl-0.1.0.html)

下载 HTML 文件后用浏览器打开，切换原始值、重建值和绝对误差。内置示例是平滑的合成气温场，图中压缩比只代表该示例。自行打开的文件留在当前设备。

## 开始使用

| 下载 | 包含内容 |
|---|---|
| [Windows x64](https://github.com/lisiqi1983/GridFurl/releases/download/v0.1.0/GridFurl-0.1.0-windows-x64.zip) | 独立命令行程序、性能测试工具、C 库和 NumPy 接口 |
| [Linux x64](https://github.com/lisiqi1983/GridFurl/releases/download/v0.1.0/GridFurl-0.1.0-linux-x64.tar.gz) | 命令行程序、C 共享库和 NumPy 接口 |
| [Linux ARM64](https://github.com/lisiqi1983/GridFurl/releases/download/v0.1.0/GridFurl-0.1.0-linux-arm64.tar.gz) | 静态命令行程序，已用 QEMU 验证 |
| [浏览器](https://github.com/lisiqi1983/GridFurl/releases/download/v0.1.0/GridFurl-0.1.0-web.zip) | WebAssembly 解码器、支持 HTTP Range 和本地文件读取的 ES 模块 |

[源码包](https://github.com/lisiqi1983/GridFurl/releases/download/v0.1.0/GridFurl-0.1.0-src.zip) · [SHA-256 校验值](https://github.com/lisiqi1983/GridFurl/releases/download/v0.1.0/SHA256SUMS.txt)

### Python

安装 NumPy 后，从解压得到的 x64 包的 `lib` 目录运行 Python。以下示例写入一个数组，随后只读一个位置的时间序列。

```python
from pathlib import Path
from tempfile import TemporaryDirectory
import numpy as np
import gridfurl as gf

a = np.arange(48 * 72 * 24, dtype=np.float32).reshape(48, 72, 24)
a = (a % 131) / np.float32(10)
with TemporaryDirectory() as folder:
    path = Path(folder) / "air.gfz"
    path.write_bytes(gf.encode(a, max_error=0.05, level="balanced"))
    with gf.Reader(path) as r:
        series = r[12, 23, :]
        assert np.max(np.abs(series.astype("f8") - a[12, 23, :])) <= 0.05
        print(series.shape)  # (24,)
```

### 命令行

输入为无文件头的小端 Float32 数组，按 C 顺序排列，最后一维变化最快。请按实际数据填写形状和误差。输出文件名必须未被占用。以下命令使用 Windows PowerShell，Linux 下可将可执行程序路径改为 `./bin/gridfurl`。

```powershell
.\bin\gridfurl.exe pack field.f32 field.gfz --shape 721x1440x504 --error 0.25 --threads 6
.\bin\gridfurl.exe info field.gfz
.\bin\gridfurl.exe verify field.gfz field.f32
.\bin\gridfurl.exe unpack field.gfz decoded.f32
```

`verify` 会解码并逐值对照原始数据。[详细指南](docs/usage.zh-CN.md#命令行)提供了可以自行生成输入的完整示例。

### 浏览器

将 Web 包中的两个文件放在同一目录，让数据服务器按原始字节提供 `.gfz` 范围请求。[部署方法与内存限制](docs/usage.zh-CN.md#浏览器)

```js
import {compile, openRemote} from './gridfurl.mjs';

const mod = await compile();
const field = await openRemote(mod, '/data/field.gfz');
const series = await field.getSeries(12, 23);
```

优化版 Wasm 核心和 JavaScript 接口经 gzip 传输合计 **6,502 字节**。在有 504 个时次的完整气温场上，先读取 87,561 字节索引，随后每个位置只需一次连续读取，数据量中位数为 10.63 KB。[实测方法](docs/benchmarks.zh-CN.md)

## 如何选精度和档位

- `--error 0` 逐位保留 Float32，包括负零和 NaN 载荷。
- 正误差限针对原单位下的每个有限值。无穷大和 NaN 保留原始位模式。排名、总和和阈值判断等衍生结果应另外验证。
- 日常使用默认的 `balanced`。频繁写入可选 `fast`，能接受更长编码时间时可尝试 `compact`。

四个完整气象字段展开为 8.37 GB 的 Float32。均衡档设各字段最大绝对误差为 0.25，归档合计 **152.53 MB**，逐位无损时为 **590.86 MB**。这些输入来自定标整数，也参与过参数选择。[测试报告](docs/benchmarks.zh-CN.md)单列了不同误差、输出内存分配以及与 SPERR 的对比。可先运行[合成测试](tools/example_bench.py)，再测自己的输入。

**版本状态**　v0.1.0 为工程预览版。GFZ v1 仍是实验格式，长期归档请保留原始数据。编码在内存中完成。坐标、时间、单位和数据来源等元数据请另存清单。

## 编译和参与开发

使用 CMake、Ninja 和支持 GNU 风格命令行的 C++17 编译器。默认构建无需其他编解码库和 GPU。

```sh
cmake -S . -B out/native -G Ninja -DCMAKE_BUILD_TYPE=Release -DGRIDFURL_BUILD_BENCH=ON
cmake --build out/native
ctest --test-dir out/native --output-on-failure
```

[构建选项](docs/usage.zh-CN.md#从源码构建) · [C 接口](include/gridfurl.h) · [C 示例](examples/minimal.c) · [固定测试向量](tests/vectors.json) · [贡献指南](CONTRIBUTING.md) · [安全反馈](SECURITY.md) · [更新记录](CHANGELOG.md)

## 开源协议与引用

GridFurl 采用 [Apache License 2.0](LICENSE)。请一并阅读[署名声明](NOTICE)和[第三方组件说明](docs/dependencies.md)。在研究中使用时请引用[具体版本](CITATION.cff)，并记录档位、分块形状和误差上限。
