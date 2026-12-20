# 使用与构建指南

[概览](../README.zh-CN.md) · [English](usage.md) · [下载 v0.1.0](https://github.com/lisiqi1983/GridFurl/releases/tag/v0.1.0) · [文件格式](format.md) · [首版构建与校验](release-builds.md)

## 选择安装方式

Windows x64 和 Linux x64 包中有 `bin`、`include`、`lib` 和 C 示例。解压后可直接在包根目录运行 `.\bin\gridfurl.exe --version` 或 `./bin/gridfurl --version`。Linux x64 预编译程序要求 glibc 提供至 `GLIBC_2.34` 的符号，libstdc++ 提供 `GLIBCXX_3.4.22` 和 `CXXABI_1.3.13`。请保留 `bin` 和 `lib` 的相对位置。较旧的发行版可从源码构建。Linux ARM64 包包含静态链接的命令行工具。

预编译包的 Python 接口在 `lib` 目录。先安装 NumPy，在该目录运行 Python 或将目录加入 `PYTHONPATH`。如果从源码编译，按下文使用 `python/` 和 `out/shared`。Web 版仅需部署 `gridfurl.wasm` 和 `gridfurl.mjs`，见下文的 HTTP 部署说明。源码示例均假设当前目录是项目根目录。

包的 SHA-256 可与同一版本的 `SHA256SUMS.txt` 核对。Windows 可用 `Get-FileHash -Algorithm SHA256`，Linux 可用 `sha256sum`。命令行返回 0 表示成功。

## 先试用

如有已生成的 `GridFurl.html`，在浏览器直接打开即可。默认展示合成山地气温，可切换原始值、重建值和绝对误差，点选位置或移动时间轴。页面的压缩比来自内置示例。点击“打开 .gfz”可以分块读取本地数据，文件留在当前设备上。独立文件没有原始值，页面只显示其误差设置。

| 需求 | 建议设置或接口 |
|---|---|
| 优先减少频繁更新的耗时 | `--level fast` |
| 第一次测试新字段 | `--level balanced`，命令行默认值 |
| 多次读取、很少重新生成 | `--level compact`，以额外编码时间换取更小体积的机会 |
| 逐位保存，包括负零与 NaN 载荷 | `--error 0` |
| 取一个数据块 | `gridfurl tile`、`gf_decode_tile`、`Reader.tile` 或 `getTile` |
| 读一个小区域或一条序列 | Python `Reader[...]` 或 JavaScript `getSeries(y,x)` |

正的 `--error` 是**原始单位下每个有限值的最大绝对误差**。例如输入以摄氏度计，设为 `0.25` 表示逐点误差最多 0.25 °C。无穷大和 NaN 保留原始位模式。正误差可能影响排序、阈值分类、累计量、概率曲线的单调性或物理边界。用来生成排名时应另测最终指标，重要的边界值可选择无损保存。

## 命令行

解压包中的命令路径为 `.\bin\gridfurl.exe` 或 `./bin/gridfurl`。也可以把 `bin` 目录加入命令搜索路径。示例用 Python 3 生成输入数据。

原始输入为无文件头、小端、C 顺序的 IEEE binary32。形状按最慢维到最快维排列。下面例子先生成 64 × 64 的测试矩阵。所有输出文件名都须未被占用。Windows 在解压包根目录运行时，将 `gridfurl` 写成 `.\bin\gridfurl.exe`。

```sh
python -c "import struct; open('wave.f32','xb').write(struct.pack('<4096f', *(i%128/8 for i in range(4096))))"
gridfurl pack wave.f32 wave.gfz --shape 64x64 --error 0.05 --tile 32x32
gridfurl info wave.gfz
gridfurl verify wave.gfz wave.f32
gridfurl tile wave.gfz 0 first-tile.f32
gridfurl unpack wave.gfz restored.f32
```

实际三维数据可用以下命令。`verify` 在解码后逐值比对，报告最大绝对误差、均方根误差和有符号平均误差。`info` 只读前 64 字节并核对文件长度。线程数默认为 1。

```sh
gridfurl pack air.f32 air.gfz --shape 721x1440x504 --error 0.25 --level balanced --threads 6
gridfurl verify air.gfz air.f32 --threads 6
gridfurl pack air.f32 air-exact.gfz --shape 721x1440x504 --error 0 --threads 6
```

## 从源码构建

需要 CMake 3.16 以上（下文 `ctest --test-dir` 命令使用 3.20 以上）和采用 GNU 风格命令行的 C++17 编译器。Windows 推荐 MinGW-w64 UCRT。以下使用 Ninja。常规构建无需外部压缩库、显卡、模型或字典。可用的 x86-64 CPU 会自动选择 AVX2 等优化路径，其余平台使用通用代码。

```sh
cmake -S . -B out/native -G Ninja -DCMAKE_BUILD_TYPE=Release -DGRIDFURL_BUILD_BENCH=ON
cmake --build out/native
ctest --test-dir out/native --output-on-failure
python tools/example_bench.py out/native/gridfurl_bench --threads 6
```

最后一条命令需要 NumPy，会生成临时的合成数据，运行 18 组测试并输出 JSON，在结束时清除临时数组。Windows 下可执行文件后缀为 `.exe`。

- `-DGRIDFURL_DISPATCH=OFF` 只编译通用代码。
- `-DGRIDFURL_SANITIZE=ON` 在支持的工具链上开启 ASan 和 UBSan。
- `-DBUILD_SHARED_LIBS=ON` 生成共享库，便于接入其他语言。
- `-DGRIDFURL_COMPARE_SPERR=ON` 单独编译对比程序，需要另行提供 SPERR 和 OpenMP。常规构建默认关闭。

## Python 和 C

### 用 x64 预编译包运行 C 示例

请在解压包根目录运行。示例自行生成一个 97 × 125 的矩阵，压缩后再解码，逐值检查最大绝对误差是否在 0.01 以内，无需下载数据。

在 Windows 的 PowerShell 中使用 MinGW-w64 GCC。将示例程序编译到 `lib` 目录，便于程序自动找到同一目录下的 DLL。

```powershell
gcc -std=c11 -DGF_SHARED -Iinclude examples/minimal.c lib/libgridfurl.dll.a -o lib/minimal.exe
.\lib\minimal.exe
```

Linux 下编译的程序会在自身所在目录的 `lib` 子目录中寻找共享库。

```sh
cc -std=c11 -Iinclude examples/minimal.c -Llib -lgridfurl -Wl,-rpath,'$ORIGIN/lib' -o minimal
./minimal
```

### 从源码构建 Python 接口所需的共享库

安装 NumPy 后，在源码仓库根目录运行以下命令。

```sh
cmake -S . -B out/shared -G Ninja -DCMAKE_BUILD_TYPE=Release -DBUILD_SHARED_LIBS=ON
cmake --build out/shared
python tests/test_python.py
```

把 `python/` 加入模块搜索路径，或把 `gridfurl.py` 和本平台的共享库放在一起。也可以通过 `GRIDFURL_LIBRARY` 指定库文件。接口要求输入已是 Float32，因此误差界针对调用者实际传入的数组。

```python
from pathlib import Path
import numpy as np
import gridfurl as gf

a = np.sin(np.arange(37 * 57 * 120, dtype=np.float32) / np.float32(97)).reshape(37, 57, 120)
blob = gf.encode(a, 0.01, level="balanced", threads=4)
with Path("sample.gfz").open("xb") as f:
    f.write(blob)
with gf.Reader("sample.gfz") as r:
    series = r[12, 23, :]
    region = r[4:18, 3:27, 24:48]
    print(r.info, series.shape, region.shape)
b = gf.decode(blob, threads=4)
assert np.max(np.abs(a.astype("f8") - b)) <= 0.01
```

Python 文件读取器支持整数、负索引、省略号、步长为 1 的切片，只读与目标相交的块。每个线程应独立打开文件。读完整数组或窗口的默认输出上限为 2 GiB，可用 `max_bytes` 调整。C 语言示例见 [minimal.c](../examples/minimal.c)。C 的索引读取器会复制前缀，可在关闭前并发解码不同块。

## 浏览器

```sh
python tools/build_web.py
node tests/web.mjs out/native/gridfurl out/web
node examples/build_demo.mjs out/native/gridfurl out/web out/GridFurl.html
```

需要 Python 3.9 以上、支持 wasm32 的 Clang 和 wasm-ld。后两步需要提供内置 fetch 的 Node.js。可选参数 `--esbuild PATH --wasm-opt PATH` 用于缩小发布文件。多个数据集复用同一份脚本和 WebAssembly 模块。开发机如果已安装 `playwright-core` 和对应的 Chromium、WebKit，可运行 `node tests/viewer.cjs` 测试离线交互。

```js
import {compile, openRemote} from './gridfurl.mjs';

const mod = await compile();
const field = await openRemote(mod, '/data/air.gfz');
const series = await field.getSeries(12, 23);
const tile = await field.getTile(0);
```

`openBlob(mod, file)` 按需读取本地文件，`open(mod, bytes)` 打开已在内存中的数据。JavaScript 的形状统一补齐为三维，可通过 `rank` 获取原始维数。网页端的整场 `decode()` 默认限制输出为 512 MiB。大数据优先按块读取。

建议给 `.gfz` 文件使用不可变 URL，原样提供字节范围请求，返回 `206` 和准确的 `Content-Range`。跨域访问要让脚本能读取该响应头。首次请求最多取 16 KiB，必要时再补齐索引。相邻的时间块会合并为至多 4 MiB 的一次读取。若服务器对首个范围请求返回 `200`，客户端会接收完整文件。脚本与 Wasm 可以分别使用 gzip 传输及缓存。

## 设计要点与边界

1. 统一的文件头和分页目录定位每个数据块。索引、文件头、各块均有独立 CRC32C。最多 16 组概率表随文件携带。
2. 编码器从粗到细补齐整数网格。允许误差区间重叠时，可以选择使相邻残差更容易压缩的值。快速档使用贪心，均衡档预看下一点，紧凑档搜索多组细分顺序和量化参数。它们遵循相同的重建规则。
3. 残差选择差分方式，游程和相对符号联合编码。两路交织熵状态共用一条位流。遇到超界值或特殊值时保留原始字面值。
4. 无损档尝试恢复定标整数，逐位复核每个重建值。其余数据可分离 Float32 的高低 16 位，或直接按原始字节存放。几乎没有冗余的数据可能略微变大。
5. 目前每次编码处理一个内存中的完整数组。分块每边 1 到 256，体积至多 65,536 个值。每文件最多 2²⁷ 块。浏览器索引至多 60 MiB，Wasm 内存上限 64 MiB，另需考虑 JavaScript 输入、缓存和输出。
6. 需要小端 IEEE binary32、就近舍入和正常的次正规数处理。构建时禁用 fast-math 和乘加收缩。坐标、单位、时间戳、物理边界、来源等由外部清单管理。校验和用于检查意外损坏，无法证明内容来源。

[格式规范](format.md)配有[独立 Python 参考读取器](../tests/spec_reader.py)和[固定测试向量](../tests/vectors.json)。[性能测试](benchmarks.zh-CN.md)单列完整文件体积、端到端编解码、重复解码和随机读取的结果。
