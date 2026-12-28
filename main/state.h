#pragma once

#include <atomic>
#include <vector>

struct MI {
    int x;
    int y;
    int w;
    int h;
};

extern std::atomic<bool> g_r;
extern std::vector<MI> g_m;
