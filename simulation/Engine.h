#pragma once
#include "Trit.h"
#include <queue>
#include <vector>
#include <functional>
#include <iostream>
#include <string>

// ==========================================
// 1. 物理事件 (Physical Event)
// ==========================================
struct Event {
    uint64_t time_ns; // 虚拟时间戳
    uint64_t seq_id;  // 绝对序列号 (解决同一纳秒内的覆盖冲突)
    std::function<void()> action;

    // 优先队列排序规则：
    // 1. 时间戳越小，优先级越高 (越早弹出)
    // 2. 时间戳相同时，序列号越小，优先级越高 (先排队的先弹出执行，后排队的后弹出以覆盖前面)
    bool operator>(const Event& other) const {
        if (time_ns == other.time_ns) {
            return seq_id > other.seq_id;
        }
        return time_ns > other.time_ns;
    }
};

// ==========================================
// 2. 仿真引擎 (Simulation Engine)
// ==========================================
class Simulator {
private:
    uint64_t current_time_ns = 0;
    uint64_t next_seq_id = 0;     // 全局发号器
    std::priority_queue<Event, std::vector<Event>, std::greater<Event>> event_queue;

public:
    uint64_t now() const { return current_time_ns; }

    // 调度未来事件：附带递增的绝对序列号
    void schedule(uint64_t delay_ns, std::function<void()> action) {
        event_queue.push({current_time_ns + delay_ns, next_seq_id++, action});
    }

    void run() {
        while (!event_queue.empty()) {
            Event e = event_queue.top();
            event_queue.pop();
            current_time_ns = e.time_ns;
            e.action();
        }
    }
};

// ==========================================
// 3. 物理导线/网络节点 (Net)
// ==========================================
class Net {
private:
    std::string name;
    Trit state;
    std::vector<std::function<void(Trit)>> listeners;

public:
    Net(std::string n) : name(n), state(Trit(0)) {}

    std::string get_name() const { return name; }
    Trit get_state() const { return state; }

    void add_listener(std::function<void(Trit)> listener) {
        listeners.push_back(listener);
    }

    void set_state(Trit new_state, uint64_t current_time) {
        if (state.to_int() != new_state.to_int()) {
            state = new_state;
            // 如果觉得终端被打印刷屏了，可以把下面这行注释掉
            // std::cout << "[Time: " << current_time << " ns] Net '" << name << "' transitioned to " << state << "\n";
            for (auto& listener : listeners) {
                listener(state);
            }
        }
    }
};