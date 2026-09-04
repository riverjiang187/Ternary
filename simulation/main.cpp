#include <iostream>
#include <vector>
#include <string>
#include <memory>
#include <cmath>
#include <iomanip> // 用于格式化输出
#include "Trit.h"
#include "Tryte.h"
#include "Engine.h"
#include "Gates.h"

// ==========================================
// 辅助工具：自动化测试框架
// ==========================================

// 1. 注入数据到总线
void inject_bus(Simulator& sim, std::vector<Net*>& bus, int val, uint64_t time_ns) {
    Tryte t(val);
    sim.schedule(time_ns, [&sim, bus, t, val]() {
        for(int i=0; i<9; ++i) {
            bus[i]->set_state(t[i], sim.now());
        }
    });
}

// 2. 读取总线数据
int read_bus(const std::vector<Net*>& bus) {
    int sum = 0;
    for(int i=0; i<9; ++i) {
        sum += bus[i]->get_state().to_int() * std::pow(3, i);
    }
    return sum;
}

// 3. 全局测试时钟
uint64_t global_test_clock = 0;
const uint64_t STEP_DELAY = 2000; // 每个测试用例间隔 2000ns

// 4. 核心测试函数：运行一个用例
void run_test_case(Simulator& sim,
                   std::vector<Net*>& bus_A,
                   std::vector<Net*>& bus_B,
                   std::vector<Net*>& bus_Sum,
                   int val_a, int val_b, const std::string& desc)
{
    // A. 准备阶段：计算预期值
    int expected = val_a + val_b;

    // B. 注入阶段
    uint64_t t_start = global_test_clock + 10;
    sim.schedule(t_start, [&sim, desc, val_a, val_b]() {
        // std::cout << "[Test Start] " << desc << ": " << val_a << " + " << val_b << "\n";
    });
    inject_bus(sim, bus_A, val_a, t_start);
    inject_bus(sim, bus_B, val_b, t_start);

    // C. 采样与验证阶段 (在注入后 1000ns 读取，保证行波进位走完)
    uint64_t t_sample = t_start + 1000;
    sim.schedule(t_sample, [&sim, bus_Sum, val_a, val_b, expected, desc]() {
        int actual = read_bus(bus_Sum);
        int diff = actual - expected;

        std::cout << std::left << std::setw(30) << desc
                  << " | Input: " << std::setw(5) << val_a << " + " << std::setw(5) << val_b
                  << " | Expect: " << std::setw(6) << expected
                  << " | Actual: " << std::setw(6) << actual;

        if (actual == expected) {
            std::cout << " | \033[1;32m[PASS]\033[0m\n"; // 绿色 PASS
        } else {
            std::cout << " | \033[1;31m[FAIL]\033[0m (Diff: " << diff << ")\n"; // 红色 FAIL
        }
    });

    // D. 复位阶段 (Reset Phase) - 极其重要！
    // 在下一个测试开始前，必须把总线清零，防止电荷残留
    uint64_t t_reset = t_sample + 100;
    inject_bus(sim, bus_A, 0, t_reset);
    inject_bus(sim, bus_B, 0, t_reset);

    // 推进全局时钟
    global_test_clock += STEP_DELAY;
}

// ==========================================
// 主程序
// ==========================================
int main() {
    std::cout << "=== Setun-R Automated Verification Suite ===\n";
    std::cout << "--------------------------------------------------------------------------------------\n";

    Simulator sim;

    // 1. 硬件连线
    std::vector<std::unique_ptr<Net>> storage_A, storage_B, storage_Sum;
    std::vector<Net*> bus_A, bus_B, bus_Sum;

    for(int i=0; i<9; ++i) {
        storage_A.push_back(std::make_unique<Net>("A[" + std::to_string(i) + "]"));
        storage_B.push_back(std::make_unique<Net>("B[" + std::to_string(i) + "]"));
        storage_Sum.push_back(std::make_unique<Net>("Sum[" + std::to_string(i) + "]"));
        bus_A.push_back(storage_A.back().get());
        bus_B.push_back(storage_B.back().get());
        bus_Sum.push_back(storage_Sum.back().get());
    }
    Net cin("Cin"), overflow("Overflow");

    // 实例化 ALU (注意：Total Ripple Delay 约为 9 * 3 * per_bit_delay)
    // 这里设为 10ns，总延迟约 270ns。我们采样等待 1000ns，足够安全。
    TryteALU alu(sim, bus_A, bus_B, cin, bus_Sum, overflow, 10);

    // 2. 开始批量测试

    // [Group 1] 基础正负运算
    run_test_case(sim, bus_A, bus_B, bus_Sum, 10, 20, "Simple Positive");
    run_test_case(sim, bus_A, bus_B, bus_Sum, -10, -20, "Simple Negative");

    // [Group 2] 零与抵消 (Zero Crossing)
    run_test_case(sim, bus_A, bus_B, bus_Sum, 42, -42, "Perfect Cancel");
    run_test_case(sim, bus_A, bus_B, bus_Sum, 100, 0, "Identity Property");

    // [Group 3] 进位链压力测试 (Carry Ripple Stress)
    // 1 + 1 + 1... 导致连续进位
    // 13 + 13 = 26 (111 + 111 = 100T)
    run_test_case(sim, bus_A, bus_B, bus_Sum, 13, 13, "Carry Ripple Gen");

    // [Group 4] 极限边界测试 (Boundary Check)
    // 9841 是 9-Trit 能表示的最大正数 (111111111)
    // 9840 + 1 = 9841
    run_test_case(sim, bus_A, bus_B, bus_Sum, 9840, 1, "Max Limit Check");

    // -9841 是最小负数
    run_test_case(sim, bus_A, bus_B, bus_Sum, -9840, -1, "Min Limit Check");

    // [Group 5] 随机复杂数测试
    run_test_case(sim, bus_A, bus_B, bus_Sum, 1234, 5678, "Large Numbers");
    run_test_case(sim, bus_A, bus_B, bus_Sum, -3000, 1500, "Mixed Large Sign");

    // [Group 6] 溢出边缘测试 (Overflow Edge)
    // 注意：ALU 应该溢出，但 bus_Sum 只能显示截断后的值
    // 9841 + 1 = 9842. 在 9-Trit 系统中会溢出变成 -9841 (类似二进制补码回绕，但三进制稍微不同)
    // 让我们看看会发生什么
    run_test_case(sim, bus_A, bus_B, bus_Sum, 9841, 1, "Overflow Trigger");

    // 3. 运行仿真
    sim.run();

    std::cout << "--------------------------------------------------------------------------------------\n";
    std::cout << "Tests Completed.\n";

    return 0;
}