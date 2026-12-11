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
    struct Node { double Cost = -1; int Parent = -1; };
    struct Candidate {
        int Index;
        double Cost, Remaining;
        bool operator<(const Candidate& other) const noexcept;
    };

    void Finish(const NavigationLayout& layout);
    Vec3 Position(const NavigationLayout& layout, int index) const;
    void Connect(const NavigationLayout& layout, int next, int parent, double cost);

    int width_, depth_, goalIndex_;
    Vec3 start_, goal_;
    float radius_;
    bool done_ = true;
    NavigationPath path_;
    std::vector<int> goalLinks_;
    std::vector<Node> nodes_;
    std::priority_queue<Candidate> open_;
};

} // namespace lv::detail
