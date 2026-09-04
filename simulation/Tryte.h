#pragma once
#include "Trit.h"
#include <array>
#include <cmath>
#include <stdexcept>

class Tryte {
private:
    // 物理层映射：9根并行的导线（总线），或者9个D触发器组成的寄存器
    // 索引 0 是最低有效位 (LST - Least Significant Trit)
    // 索引 8 是最高有效位 (MST - Most Significant Trit)
    std::array<Trit, 9> trits;

public:
    // 默认构造：全 0 (相当于硬件上电复位，全部接地)
    Tryte() {
        for (int i = 0; i < 9; ++i) {
            trits[i] = Trit(0);
        }
    }

    // 核心算法：将现代十进制整数，硬编码烧录进 9-Trit 物理寄存器
    Tryte(int decimal_value) {
        if (decimal_value < -9841 || decimal_value > 9841) {
            throw std::out_of_range("🔥 [BUS OVERFLOW] Value out of 9-Trit range (-9841 to +9841)!");
        }

        int n = decimal_value;
        for (int i = 0; i < 9; ++i) {
            int rem = n % 3;
            n = n / 3;

            // 平衡三进制的核心进位逻辑 (Balanced Ternary Carry Logic)
            if (rem == 2) {
                rem = -1;
                n++; // 向高位进 1
            } else if (rem == -2) {
                rem = 1;
                n--; // 向高位借 1
            }

            trits[i] = Trit(rem);
        }
    }

    // 探针读取：将 9 根导线上的电平翻译回十进制整数，方便我们人类查看
    int to_int() const {
        int sum = 0;
        for (int i = 0; i < 9; ++i) {
            sum += trits[i].to_int() * std::pow(3, i);
        }
        return sum;
    }

    // 允许像数组一样通过索引访问单根导线 (Trit)
    Trit& operator[](int index) {
        if (index < 0 || index >= 9) throw std::out_of_range("Pin index out of bounds!");
        return trits[index];
    }

    const Trit& operator[](int index) const {
        if (index < 0 || index >= 9) throw std::out_of_range("Pin index out of bounds!");
        return trits[index];
    }

    // 打印输出重载：从高位(MST)到低位(LST)打印波形
    friend std::ostream& operator<<(std::ostream& os, const Tryte& t) {
        os << "[ ";
        for (int i = 8; i >= 0; --i) { // 习惯上高位在左边
            os << t.trits[i] << " ";
        }
        os << "]";
        return os;
    }
};