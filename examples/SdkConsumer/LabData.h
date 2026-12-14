#pragma once
#ifdef MINVEX_LAB_CROWD
#include "Transit.h"
#endif
#include <minvex/Traffic.h>
#include <minvex/Field.h>

namespace lab {
inline lv::Traffic Roads() {
    return lv::Traffic({{-14.375f,0,0},{-3.375f,0,0},{13.5f,0,0},{0,0,-14.375f},{0,0,-3.375f},{0,0,13.5f}},
        {{0,1,4,{80,0,35},1},{1,2,4},{3,4,4,{80,40,35},1},{4,5,4}},
        {{{0,1},5},{{0,1},1},{{2,3},5},{{2,3},1}},{.1,4,10,17});
}
} // namespace lab
