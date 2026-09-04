#pragma once
#include <iostream>
#include <stdexcept>
#include <string>

// 物理层异常：模拟两条信号线同时拉高导致的硬件短路
class HardwareShortException : public std::runtime_error {
public:
    HardwareShortException(const std::string& msg) : std::runtime_error("🔥 [HARDWARE FATAL] " + msg) {}
};

class Trit {
private:
    // 底层物理寄存器：只用最低的 2-bit
    // 00 = 0 (GND)
    // 01 = 1 (+5V)
    // 10 = -1 (-5V)
    // 11 = 短路 (非法状态)
    uint8_t state;

    // 内部物理状态校验
    void check_physics() const {
        if ((state & 0b11) == 0b11) {
            throw HardwareShortException("Trit state is 11 (Short Circuit Detected)!");
        }
    }

public:
    // 默认构造为 0
    Trit() : state(0b00) {}

    // 从整数初始化 (-1, 0, 1)
    Trit(int val) {
        if (val == 0) state = 0b00;
        else if (val == 1) state = 0b01;
        else if (val == -1) state = 0b10;
        else throw std::invalid_argument("Invalid Trit value. Must be -1, 0, or 1.");
    }

    // 内部位掩码直接构造（用于逻辑门运算后）
    static Trit from_bits(uint8_t bits) {
        Trit t;
        t.state = bits & 0b11; // 屏蔽高位，只取低 2-bit
        t.check_physics();
        return t;
    }

    // 获取十进制真值
    int to_int() const {
        check_physics();
        if (state == 0b00) return 0;
        if (state == 0b01) return 1;
        if (state == 0b10) return -1;
        return 0; // Unreachable
    }

    // ---------------------------------------------------------
    // 基础逻辑门 (Basic Logic Gates) - 物理层映射
    // ---------------------------------------------------------

    // 1. STI (标准三进制反相器 Standard Ternary Inverter)
    // 物理逻辑：1变-1，-1变1，0不变。
    // 运算符重载：使用按位取反符号 ~
    Trit operator~() const {
        if (state == 0b00) return Trit(0);
        if (state == 0b01) return Trit(-1);
        if (state == 0b10) return Trit(1);
        return Trit(0);
    }

    // 2. Min 门 (最小门，等效于三进制 AND)
    // 物理逻辑：取两者中较小的值。
    // 运算符重载：使用按位与符号 &
    Trit operator&(const Trit& other) const {
        int a = this->to_int();
        int b = other.to_int();
        return Trit(std::min(a, b));
    }

    // 3. Max 门 (最大门，等效于三进制 OR)
    // 物理逻辑：取两者中较大的值。
    // 运算符重载：使用按位或符号 |
    Trit operator|(const Trit& other) const {
        int a = this->to_int();
        int b = other.to_int();
        return Trit(std::max(a, b));
    }

    // 打印输出重载 (方便示波器/终端查看)
    friend std::ostream& operator<<(std::ostream& os, const Trit& t) {
        int val = t.to_int();
        if (val == -1) os << "-";
        else if (val == 1) os << "+";
        else os << "0";
        return os;
    }
};