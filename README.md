# cpp-kv-budget-guard (`kvbg`)

纯 C++20、零外部依赖的离线 LLM 推理显存预算、PagedAttention 分块碎片率与 Roofline 理论延迟下界审计工具（支持 OASIS SARIF v2.1.0 输出）。

> **重要声明**：本工具输出的 TPOT / TTFT 与吞吐上限均为**纯离线解析 Roofline 理论下界**，**不是**实机硬件 kernel 基准测试结果，也不包含通信开销、算子融合损耗或真实权重文件解析。

## 动机与定位

- 补充 `pyo3-weights-guard` 在权重静态布局之外留下的推理期缺口：离线估算总权重、MoE 激活参数带宽、KV cache（MHA / GQA / MQA / MLA / SWA / 混合循环层）、PagedAttention 分块浪费、投机解码草稿模型、LoRA/Adapter 开销与统一内存安全上限。
- 采用 `uint64_t` 溢出安全精确整数运算，显式检测朴素 `uint32_t` KV 索引/容量溢出、`int64_t` 溢出与精确 `uint64_t` 溢出（`KBG002`）。
- 提供 12 条确定性审计规则（`KBG001..KBG012`）、带过期校验的策略豁免（`--policy` + `--as-of YYYY-MM-DD`）、方案回归对比（`diff-plan`）与 SARIF v2.1.0 报告输出。

## 已核验参考资料

以下全部 13 个外部链接均在本轮通过 `curl` 实测返回 **HTTP 200**（超时的 3 个链接已剔除，不予收录）：

- [fiale-plus/qwen4-m3pro-turbo](https://github.com/fiale-plus/qwen4-m3pro-turbo) — 36GB 统一内存 Mac 上独立 C++20/Metal 4 运行时案例（本轮选题动机来源之一）
- [OpenAI: From better models to faster inference with Etched](https://openai.com/index/faster-inference-with-etched) — 推理性能上限与理论屋顶线分析参考
- [dddd56656/pyo3-weights-guard](https://github.com/dddd56656/pyo3-weights-guard) — 互补的权重静态校验工具
- [vllm-project/vllm](https://github.com/vllm-project/vllm) — PagedAttention 分块 KV 内存模型参考
- [ggml-org/llama.cpp](https://github.com/ggml-org/llama.cpp) — 量化块格式参考项目
- [ggml-common.h](https://github.com/ggml-org/llama.cpp/blob/master/ggml/src/ggml-common.h) — `q8_0` / `q6_k` / `q5_k` / `q4_k` / `q4_0` / `q2_k` 块元素数与字节数定义
- [OASIS SARIF Specification (oasis-tcs/sarif-spec)](https://github.com/oasis-tcs/sarif-spec) — SARIF v2.1.0 规范仓库
- [SARIF v2.1.0 JSON Schema](https://json.schemastore.org/sarif-2.1.0.json) — SARIF 输出 Schema URI
- [RFC 8259: The JavaScript Object Notation (JSON) Data Interchange Format](https://datatracker.ietf.org/doc/html/rfc8259) — 严格 JSON 解析与转义依据
- [arXiv:2405.04434 — DeepSeek-V2: A Strong, Economical, and Efficient Mixture-of-Experts Language Model](https://arxiv.org/abs/2405.04434) — MLA 潜变量 KV 压缩公式参考
- [arXiv:2309.17453 — Efficient Streaming Language Models with Attention Sinks](https://arxiv.org/abs/2309.17453) — 滑动窗口 + Sink Token 有效上下文参考
- [arXiv:1911.02150 — Fast Transformer Decoding: One Write-Head is All You Need](https://arxiv.org/abs/1911.02150) — MQA 单头 KV 思路参考
- [Wikipedia: Roofline model](https://en.wikipedia.org/wiki/Roofline_model) — 脊点（ridge point）、算术强度与访存/算力受限区间定义

## 复用标准/公式 vs 精简自研胶水层

| 层级 | 内容 |
|---|---|
| 复用的开放标准与公式 | RFC 8259 严格 JSON 规则、OASIS SARIF v2.1.0 Schema、ggml 量化块尺寸（`fp32`/`fp16`/`bf16`/`fp8`/`int8`/`q8_0`/`q6_k`/`q5_k`/`q4_k`/`q4_0`/`q2_k`）、PagedAttention `ceil_div(eff_seq, block_size)` 分块公式、MHA/GQA/MQA/MLA/SWA KV 容量公式、Roofline 解析下界公式 |
| 自研精简胶水层 | 受限 JSON 解析与序列化器（4 MiB 上限、嵌套深度 64、拒收 BOM / 重复键 / 尾随 token / 非法 UTF-8 / 控制字符 / 非有限浮点，保留完整 `uint64_t` 与 `int64_t` 整数精度）、溢出安全算术（`checked_math.hpp`）、O(1) 整数最大批次/最大上下文求解器、12 条规则评估引擎、ISO 日期豁免校验与多格式 CLI 报告器 |

### 量化块字节表（与 `ggml-common.h` 对齐）

| 方案 | 块元素数 | 块字节数 | 等效字节/参数 | 是否视为未压缩 KV |
|---|---:|---:|---:|---|
| `fp32` | 1 | 4 | 4.0000 | 是 |
| `fp16` / `bf16` | 1 | 2 | 2.0000 | 是 |
| `fp8` / `int8` | 1 | 1 | 1.0000 | 否 |
| `q8_0` | 32 | 34 | 1.0625 | 否 |
| `q6_k` | 256 | 210 | 0.8203 | 否 |
| `q5_k` | 256 | 176 | 0.6875 | 否 |
| `q4_k` | 256 | 144 | 0.5625 | 否 |
| `q4_0` | 32 | 18 | 0.5625 | 否 |
| `q2_k` | 256 | 84 | 0.3281 | 否 |

> 注：参数量或向量维度未按块大小整除时，采用 `ceil(count / block_elems) * block_bytes` 进行保守对齐。

## 审计规则（`KBG001..KBG012`）

| 规则 | 级别 | 触发条件 |
|---|---|---|
| `KBG001` | `error` | 总分配内存超过可用预算（OOM 风险） |
| `KBG002` | `error` | 朴素 `uint32_t` KV cache 维度/字节积溢出、`int64_t` 溢出或精确 `uint64_t` 尺寸溢出 |
| `KBG003` | `error` | 统一内存（`unified`）主机分配超出 `unified_usable_ratio` 安全占比 |
| `KBG004` | `warning` | KV cache 与块表元数据占可用内存比例 `>= max_kv_share`（默认 `50%`） |
| `KBG005` | `warning` | PagedAttention 内部碎片率 `> max_fragmentation`（默认 `25%`） |
| `KBG006` | `error` | 在策略要求或存在内存/KV 压力时仍使用 `fp32`/`fp16`/`bf16` 未压缩 KV cache |
| `KBG007` | `error` | Decode 理论 TPOT 下界或 MoE 激活专家访存时间超过 `target_tpot_ms` |
| `KBG008` | `warning` | Decode 算术强度低于硬件脊点的 `min_ridge_ratio`（默认 `2%`，可通过 `--policy` 调高） |
| `KBG009` | `warning` | OS/驱动预留或激活工作区为 0 或低于策略最小余量（默认离散 512 MiB / 统一 1024 MiB / 工作区 256 MiB） |
| `KBG010` | `error` | 投机草稿模型或 LoRA/Adapter 开销导致超预算，或使最大批次跌破 `min_batch_size` |
| `KBG011` | `warning` | `--policy` 中的豁免已过期（相对 `--as-of YYYY-MM-DD`）或缺少有效 `reason`/`owner`/`expires`/`rule_id`（`KBG011` 自身不可被豁免） |
| `KBG012` | `error` | 不支持的量化/注意力/内存模式、非法几何参数或缺失必填逻辑字段（`kv_layers > n_layers` 时仍会执行 `KBG002` KV 溢出检查） |

> 说明：现实模型权重经常超过 4 GiB，因此 `KBG002` 不对合法的 64 位权重文件误报 `uint32_t` 溢出，仅针对经典的朴素 `uint32_t` KV cache 索引/容量积以及所有 sizing 的 `int64_t` / `uint64_t` 溢出触发告警。另外，默认 `min_ridge_ratio=0.02` 使 `batch=1` 的 4-bit 统一内存单流解码（约占脊点 3.7%）不会产生误报；面向高吞吐数据中心的策略可通过 `--policy` 提高该阈值。

## 构建、测试与实测命令

### Windows MSVC（Release，已实测通过）

在 VS 2022 `vcvars64.bat` 环境下执行：

```bat
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build
ctest --test-dir build --output-on-failure -V
```

实测结果（MSVC 19.44.35230.0，CMake 4.4.4，Ninja 1.13.2，编译选项 `/W4 /permissive- /utf-8 /EHsc`，**0 warnings / 0 errors**）：

- `kvbg_unit_tests`: `passed=120, failed=0`（0.05s）
- `kvbg_cli_smoke`: `passed=21, failed=0`（10.44s）
- CTest 总结：`100% tests passed out of 2`

### CLI 子命令与退出码

- `0`：正常完成且无触发失败阈值的告警（`--version`、`rules`、`estimate`、`demo` 全通过、干净 `audit`、无回归 `diff-plan`）
- `1`：文件缺失、I/O 错误、超大（> 4 MiB）、深嵌套（> 64）、BOM、非法 UTF-8、重复键、尾随 token、非法字段 JSON 类型或非法 CLI 参数/日期
- `2`：`audit` 发现 `error`（或 `--strict` 下发现 `warning`），或 `diff-plan --strict` 判定 `regressed`，或 `demo` 自检未通过

### 本轮实测 CLI 输出摘要

```text
kvbg --version                                                                   -> exit 0  (kvbg 0.1.0)
kvbg demo --format text                                                          -> exit 0  (all_passed=true, all_12_rules_hit=true, temp_files_created=0, temp_dir_cleaned=true)
kvbg estimate examples/clean/unified_36gb_gqa_q4.json                            -> exit 0  (total=20782.14 MiB / 27648.00 MiB, max_batch=13, max_seq=55776, TPOT>=123.80 ms [memory-bound])
kvbg estimate examples/clean/mla_hybrid_fp8.json                                 -> exit 0  (total=61380.58 MiB / 81920.00 MiB, max_batch=159, max_seq=405792, TPOT>=4.57 ms [memory-bound])
kvbg audit examples/clean/unified_36gb_gqa_q4.json --strict                      -> exit 0  (active=0)
kvbg audit examples/clean/mla_hybrid_fp8.json --strict                           -> exit 0  (active=0)
kvbg audit examples/vulnerable/all_rules.json --as-of 2026-12-20 --strict        -> exit 2  (active=12: error=7, warning=5)
kvbg audit examples/vulnerable/all_rules.json --policy examples/policy.json \
  --as-of 2026-12-20 --format sarif --strict                                     -> exit 2  (SARIF 2.1.0, active=12, suppressed=1 [KBG008], expired_suppressions=1 [KBG004/KBG011])
kvbg audit examples/vulnerable/overflow_and_geometry.json --as-of 2026-12-20     -> exit 2  (active=10: error=8, warning=2; u32/i64/u64 overflow + KBG012)
kvbg audit examples/vulnerable/paged_sla_moe_draft.json --as-of 2026-12-20       -> exit 2  (active=8: error=4, warning=4)
kvbg audit examples/vulnerable/oom_unified_uncompressed.json --as-of 2026-12-20  -> exit 2  (active=7: error=5, warning=2)
kvbg diff-plan examples/clean/unified_36gb_gqa_q4.json \
  examples/vulnerable/oom_unified_uncompressed.json --as-of 2026-12-20 --strict  -> exit 2  (verdict=regressed, +24992.74 MiB, max_batch -13, TPOT +174.71 ms, new=7)
```

`demo` 规则命中次数实测：`KBG001=3, KBG002=2, KBG003=1, KBG004=2, KBG005=1, KBG006=3, KBG007=2, KBG008=3, KBG009=2, KBG010=1, KBG011=1, KBG012=5`。

## 局限性说明

- **纯离线解析模型**：`TPOT` / `TTFT` / `tok/s` 仅由 `2 * active_params` FLOPs 与理论访存字节数估算，不含实机 kernel 调度、算子融合、反量化微指令开销、张量并行/流水线通信（NVLink/PCIe/RDMA）、KV prefix cache 复用或操作系统真实分页抖动。
- **不读取真实权重文件**：输入为声明式 JSON Profile，不解析 Safetensors/GGUF 二进制权重（权重格式检查请配合 `pyo3-weights-guard`）。
- **本地验证范围**：本地环境未安装 GCC/Clang，仅在 Windows MSVC 19.44 Release（`/W4 /permissive- /utf-8 /EHsc`）下完成实测；Ubuntu GCC/Clang ASan+UBSan 构建测试已在 `.github/workflows/ci.yml` 中配置，待 GitHub Actions 远端执行。
