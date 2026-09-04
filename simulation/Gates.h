 #pragma once
#include "Engine.h"
#include <vector>
#include <memory>
#include <string>

// ==========================================
// 1. 基础逻辑门 (The Atomic Trinity)
// ==========================================

// STI 反相器 (Standard Ternary Inverter)
class STIGate {
private:
    Simulator& sim; Net& in_net; Net& out_net; uint64_t delay;
public:
    STIGate(Simulator& s, Net& i, Net& o, uint64_t d)
        : sim(s), in_net(i), out_net(o), delay(d) {
        in_net.add_listener([this](Trit val) {
            this->sim.schedule(this->delay, [this, val]() {
                this->out_net.set_state(~val, this->sim.now());
            });
        });
    }
};

// Min 门 (And)
class MinGate {
private:
    Simulator& sim; Net& a; Net& b; Net& out; uint64_t delay;
public:
    MinGate(Simulator& s, Net& in_a, Net& in_b, Net& out_n, uint64_t d)
        : sim(s), a(in_a), b(in_b), out(out_n), delay(d) {
        auto eval = [this](Trit) {
            Trit res = this->a.get_state() & this->b.get_state();
            this->sim.schedule(this->delay, [this, res]() {
                this->out.set_state(res, this->sim.now());
            });
        };
        a.add_listener(eval); b.add_listener(eval);
    }
};

// Max 门 (Or)
class MaxGate {
private:
    Simulator& sim; Net& a; Net& b; Net& out; uint64_t delay;
public:
    MaxGate(Simulator& s, Net& in_a, Net& in_b, Net& out_n, uint64_t d)
        : sim(s), a(in_a), b(in_b), out(out_n), delay(d) {
        auto eval = [this](Trit) {
            Trit res = this->a.get_state() | this->b.get_state();
            this->sim.schedule(this->delay, [this, res]() {
                this->out.set_state(res, this->sim.now());
            });
        };
        a.add_listener(eval); b.add_listener(eval);
    }
};

// ==========================================
// 2. 结构级半加器 (Structural Half-Adder)
// ==========================================
class HalfAdder {
private:
    Simulator& sim;
    Net const_zero; // GND

    // 内部连线
    std::shared_ptr<Net> n_min_ab;
    std::shared_ptr<Net> n_max_ab;
    std::shared_ptr<Net> n_filtered_neg;

    // 逻辑门实例
    std::unique_ptr<MinGate> g_min_ab;
    std::unique_ptr<MaxGate> g_max_ab;
    std::unique_ptr<MinGate> g_filter;
    std::unique_ptr<MaxGate> g_final_carry;

    // Sum 逻辑门 (查找表模拟)
    class SumGate {
        Simulator& s; Net& a; Net& b; Net& out; uint64_t d;
    public:
        SumGate(Simulator& sim, Net& na, Net& nb, Net& no, uint64_t delay)
            : s(sim), a(na), b(nb), out(no), d(delay) {
            auto eval = [this](Trit) {
                int ia = this->a.get_state().to_int();
                int ib = this->b.get_state().to_int();
                int res = 0;
                // Sum Truth Table
                if (ia==-1 && ib==-1) res=1;
                else if (ia==-1 && ib==0) res=-1;
                else if (ia==-1 && ib==1) res=0;
                else if (ia==0 && ib==-1) res=-1;
                else if (ia==0 && ib==0) res=0;
                else if (ia==0 && ib==1) res=1;
                else if (ia==1 && ib==-1) res=0;
                else if (ia==1 && ib==0) res=1;
                else if (ia==1 && ib==1) res=-1;

                this->s.schedule(this->d, [this, res]() {
                    this->out.set_state(Trit(res), this->s.now());
                });
            };
            a.add_listener(eval); b.add_listener(eval);
        }
    };
    std::unique_ptr<SumGate> g_sum;

public:
    HalfAdder(Simulator& s, Net& a, Net& b, Net& sum, Net& carry, uint64_t d)
        : sim(s), const_zero("GND")
    {
        const_zero.set_state(Trit(0), 0);

        // 初始化导线
        n_min_ab = std::make_shared<Net>("Min(A,B)");
        n_max_ab = std::make_shared<Net>("Max(A,B)");
        n_filtered_neg = std::make_shared<Net>("Filter_Neg");

        // 1. 进位逻辑: Carry = Max(Min(A,B), Min(Max(A,B), 0))
        g_min_ab = std::make_unique<MinGate>(s, a, b, *n_min_ab, d);
        g_max_ab = std::make_unique<MaxGate>(s, a, b, *n_max_ab, d);
        g_filter = std::make_unique<MinGate>(s, *n_max_ab, const_zero, *n_filtered_neg, d);
        g_final_carry = std::make_unique<MaxGate>(s, *n_min_ab, *n_filtered_neg, carry, d);

        // 2. 本位和逻辑
        g_sum = std::make_unique<SumGate>(s, a, b, sum, d*3);
    }
};

// ==========================================
// 3. 全加器 (Full-Adder)
// ==========================================
class FullAdder {
private:
    Simulator& sim;
    std::shared_ptr<Net> net_temp_sum;
    std::shared_ptr<Net> net_carry1;
    std::shared_ptr<Net> net_carry2;
    std::unique_ptr<HalfAdder> ha1;
    std::unique_ptr<HalfAdder> ha2;

public:
    FullAdder(Simulator& s, Net& a, Net& b, Net& c_in, Net& sum, Net& c_out, uint64_t delay)
        : sim(s) {

        net_temp_sum = std::make_shared<Net>("FA_Int_Sum");
        net_carry1 = std::make_shared<Net>("FA_Int_C1");
        net_carry2 = std::make_shared<Net>("FA_Int_C2");

        ha1 = std::make_unique<HalfAdder>(s, a, b, *net_temp_sum, *net_carry1, delay/2);
        ha2 = std::make_unique<HalfAdder>(s, *net_temp_sum, c_in, sum, *net_carry2, delay/2);

        // 进位合并逻辑 (模拟电压饱和)
        auto merge_carry = [this, &c_out](Trit /*ignored*/) {
            int c1 = this->net_carry1->get_state().to_int();
            int c2 = this->net_carry2->get_state().to_int();
            int final_c = c1 + c2;
            if (final_c > 1) final_c = 1;
            if (final_c < -1) final_c = -1;

            this->sim.schedule(0, [this, &c_out, final_c]() {
                c_out.set_state(Trit(final_c), this->sim.now());
            });
        };
        net_carry1->add_listener(merge_carry);
        net_carry2->add_listener(merge_carry);
    }
};

// ==========================================
// 4. 9-Trit ALU (Ripple Carry Adder)
// ==========================================
class TryteALU {
private:
    Simulator& sim;
    std::vector<std::shared_ptr<Net>> carry_chain;
    std::vector<std::shared_ptr<FullAdder>> adders;

public:
    TryteALU(Simulator& s,
             std::vector<Net*>& inputs_A,
             std::vector<Net*>& inputs_B,
             Net& cin_glabal,
             std::vector<Net*>& outputs_Sum,
             Net& cout_overflow,
             uint64_t per_bit_delay)
             : sim(s)
    {
        // 创建 8 根内部进位链
        for(int i=0; i<8; ++i) {
            carry_chain.push_back(std::make_shared<Net>("Carry_Bit_" + std::to_string(i)));
        }

        // 创建 9 个全加器并串联
        for(int i=0; i<9; ++i) {
            Net& current_cin = (i == 0) ? cin_glabal : *carry_chain[i-1];
            Net& current_cout = (i == 8) ? cout_overflow : *carry_chain[i];

            adders.push_back(std::make_shared<FullAdder>(
                sim, *inputs_A[i], *inputs_B[i], current_cin, *outputs_Sum[i], current_cout, per_bit_delay
            ));
        }
    }
};