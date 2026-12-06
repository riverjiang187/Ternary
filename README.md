# Ternary

平衡三进制（Balanced Ternary: `-1 / 0 / +1`，对应硬件电平 `-5V / 0V / +5V`）计算机项目，包含 C++ 逻辑仿真、LTspice 电路仿真以及 KiCad 10 硬件电路与 PCB 设计。

---

## 目录结构

```text
Ternary/
├── simulation/                     # C++ 逻辑仿真（Trit / Tryte / Gates / TryteALU）
├── ltspice/                        # LTspice 电路仿真（.asc / .asy）
└── hardware/                       # KiCad 10 硬件工程与公共可复用模块库
    ├── _libs/
    │   ├── modules/                # 干净的标准母版子电路（纯逻辑，零工程实例污染）
    │   │   ├── T_Mux_Core.kicad_sch
    │   │   ├── STI_Gate_Core.kicad_sch
    │   │   ├── Min_Gate_Core.kicad_sch
    │   │   ├── Max_Gate_Core.kicad_sch
    │   │   ├── Half_Adder_Core.kicad_sch
    │   │   └── Full_Adder_Core.kicad_sch
    │   ├── blocks/                 # KiCad 10 原生 Design Blocks 库（原理图 + PCB 片段）
    │   │   └── Ternary.kicad_blocks/
    │   │       └── T_Mux.kicad_block/
    │   └── scripts/
    │       └── sync_module.py      # 模块拉取（pull）与反哺入库（publish）脚本
    ├── T_Mux/                      # 三进制多路选择器（核心基础单元）
    ├── STI_Gate/                   # 标准三进制反相器（STI）
    ├── Min_Gate/                   # 三进制与门（MIN）
    ├── Max_Gate/                   # 三进制或门（MAX）
    ├── Half_Adder/                 # 三进制半加器
    └── Full_Adder/                 # 三进制全加器
```

每个板卡目录都是**100% 自包含的独立 KiCad 工程**：

```text
hardware/<Board>/
├── <Board>.kicad_pro               # KiCad 工程文件
├── <Board>.kicad_sch               # 顶层原理图：仅放对外排针接口与电源（+5V/-5V/GND）
├── <Board>.kicad_pcb               # PCB 版图文件
├── design-block-lib-table          # 自动关联 ../_libs/blocks/Ternary.kicad_blocks
├── sheets/                         # 仅属本工程的层次子图（绝对不使用 ../ 跨工程引用）
├── doc/                            # 预留：存放本板连线图、真值表、测试记录等
└── fab/                            # 打板与采购文件（通用 Gerber+钻孔 ZIP、标准 BOM/CPL CSV）
```

---

## 模块复用工作流（不破坏旧板子、也不用重画 `T_Mux`）

> **核心原则**：任何板卡工程只引用自己 `sheets/` 下的本地子图，永远不写 `../` 跨工程引用别的板卡。修改公共母版不会影响任何已完成的旧板子。

### 1. 查看所有可用公共核心模块

```bash
python3 hardware/_libs/scripts/sync_module.py list
```

### 2. 新建一个板卡并拉取所需核心模块

以新建 `Full_Adder` 为例：

```bash
# 1) 初始化目录（创建 sheets/、空 doc/ 与 design-block-lib-table）
python3 hardware/_libs/scripts/sync_module.py init Full_Adder

# 2) 拉取所需核心子图（自动递归拉取依赖，例如拉 Half_Adder_Core 会自动带入 T_Mux_Core）
python3 hardware/_libs/scripts/sync_module.py pull Full_Adder Half_Adder_Core
```

然后在 KiCad 中：
1. 在 `hardware/Full_Adder/` 下新建 `Full_Adder.kicad_pro`；
2. 顶层 `Full_Adder.kicad_sch` 放置对外排针和指向 `sheets/Full_Adder_Core.kicad_sch` 的子页框；
3. 在 `sheets/Full_Adder_Core.kicad_sch` 中放置子页框，文件名直接填同级目录的 `Half_Adder_Core.kicad_sch` 或 `T_Mux_Core.kicad_sch`；
4. 也可打开 KiCad 10 的 **视图 → 面板 → Design Blocks**，直接从 `Ternary` 库拖入 `T_Mux`（含原理图与 PCB 核心布局片段）。

### 3. 将新验证好的 Core 反哺入库（供后续整机/ALU 复用）

```bash
python3 hardware/_libs/scripts/sync_module.py publish Full_Adder
```

脚本会自动剥离单板位号实例、规范同级子图路径，并保存干净母版到 `hardware/_libs/modules/Full_Adder_Core.kicad_sch`。

---

## 向完整三进制计算机演进

随着模块逐步向上累积（`T_Mux → Gates → Half_Adder → Full_Adder → TryteALU / Register / Control`），所有验证通过的纯逻辑核心都沉淀在 `hardware/_libs/modules/` 中：

- **单大主板路线**：新建 `hardware/Ternary_Computer/` 单一工程，将所需 `*_Core` 全部 `pull` 进它的 `sheets/`，在同一个 KiCad 工程内通过多层层次原理图 + KiCad 10 多通道布局复用完成整板设计；
- **背板 + 功能插卡路线**：沿用完全相同的板卡结构，分别建立 `ALU_Board`、`Register_Board`、`Control_Board` 与 `Backplane`，复用同一套 `_libs/modules/` 核心子图，零返工。
