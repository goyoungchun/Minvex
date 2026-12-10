#pragma once

#include <minvex/Simulation.h>

#include <queue>

namespace lv::detail {

bool FinitePosition(Vec3 position);
void ValidateNavigationRadius(const NavigationLayout& layout, float radius);
Vec3 CellCenter(const NavigationLayout& layout, int x, int z);
double DistanceXZ(Vec3 from, Vec3 to);

class NavigationSearch {
public:
    NavigationSearch(const NavigationGrid& grid, Vec3 start, Vec3 goal, float radius);
    unsigned Advance(const NavigationGrid& grid, unsigned budget);
    bool Done() const noexcept { return done_; }
    NavigationPath TakePath() { return std::move(path_); }

private:
    struct Node { int Cost = -1, Parent = -1; };
    struct Candidate {
        int Index, Cost, Remaining;
        bool operator<(const Candidate& other) const noexcept;
    };

    void Finish(const NavigationLayout& layout);
    int Heuristic(int index) const;

    int width_, startIndex_ = 0, goalIndex_ = 0;
    Vec3 start_, goal_;
    float radius_;
    bool done_ = true;
    NavigationPath path_;
    std::vector<Node> nodes_;
    std::priority_queue<Candidate> open_;
};

} // namespace lv::detail
