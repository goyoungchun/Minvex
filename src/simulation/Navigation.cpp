#include "NavigationSearch.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <stdexcept>
#include <tuple>

namespace lv {
namespace {

struct Point { double X, Z; };

Point GridPoint(const NavigationLayout& layout, Vec3 point) {
    return {(double(point.X) - layout.Origin.X) / layout.CellSize,
            (double(point.Z) - layout.Origin.Z) / layout.CellSize};
}

bool ClipAxis(double origin, double delta, double min, double max, double& enter, double& leave) {
    if (delta == 0) { return origin >= min && origin <= max; }
    const double first = (min - origin) / delta, second = (max - origin) / delta;
    enter = std::max(enter, std::min(first, second));
    leave = std::min(leave, std::max(first, second));
    return enter <= leave;
}

Vec3 PointAt(Vec3 from, Vec3 to, double fraction, float elevation) {
    return {static_cast<float>(std::lerp(double(from.X), double(to.X), fraction)),
            elevation, static_cast<float>(std::lerp(double(from.Z), double(to.Z), fraction))};
}

} // namespace

NavigationGrid::NavigationGrid(NavigationLayout layout) : layout_(layout) {
    if (layout.Width < 1 || layout.Width > MaxNavigationSide ||
        layout.Depth < 1 || layout.Depth > MaxNavigationSide ||
        !detail::FinitePosition(layout.Origin) || std::abs(layout.Origin.X) > 10000 || std::abs(layout.Origin.Z) > 10000 ||
        !std::isfinite(layout.CellSize) || layout.CellSize < 0.01f || layout.CellSize > 1000) {
        throw std::invalid_argument("Invalid navigation layout.");
    }
    cells_.resize(static_cast<std::size_t>(layout.Width) * layout.Depth);
}

void NavigationGrid::Count(NavigationObstacle obstacle, int delta) {
    for (int z = obstacle.Z; z < obstacle.Z + obstacle.Depth; ++z) {
        for (int x = obstacle.X; x < obstacle.X + obstacle.Width; ++x) {
            auto& cell = cells_[static_cast<std::size_t>(z * layout_.Width + x)];
            auto& count = obstacle.Transient ? cell.Transient : cell.Solid;
            if (delta > 0) { ++count; }
            else { --count; }
        }
    }
}

void NavigationGrid::SetObstacle(NavigationObstacleId id, NavigationObstacle obstacle) {
    if (obstacle.X < 0 || obstacle.Z < 0 || obstacle.Width < 1 || obstacle.Depth < 1 ||
        obstacle.X > layout_.Width - obstacle.Width || obstacle.Z > layout_.Depth - obstacle.Depth) {
        throw std::invalid_argument("Navigation obstacle is outside the grid.");
    }
    auto entry = std::ranges::find(obstacles_, id, &Entry::Id);
    bool solidChanged = !obstacle.Transient;
    if (entry == obstacles_.end()) {
        if (obstacles_.size() == MaxNavigationObstacles) { throw std::length_error("Too many navigation obstacles."); }
        obstacles_.push_back({id, obstacle});
    } else {
        if (entry->Obstacle == obstacle) { return; }
        solidChanged = solidChanged || !entry->Obstacle.Transient;
        Count(entry->Obstacle, -1);
        entry->Obstacle = obstacle;
    }
    Count(obstacle, 1);
    if (solidChanged) { ++solidRevision_; }
}

bool NavigationGrid::RemoveObstacle(NavigationObstacleId id) {
    const auto entry = std::ranges::find(obstacles_, id, &Entry::Id);
    if (entry == obstacles_.end()) { return false; }
    if (!entry->Obstacle.Transient) { ++solidRevision_; }
    Count(entry->Obstacle, -1);
    obstacles_.erase(entry);
    return true;
}

std::optional<NavigationBlock> NavigationGrid::Trace(Vec3 from, Vec3 to, float radius, bool includeTransient) const {
    detail::ValidateNavigationRadius(layout_, radius);
    if (!detail::FinitePosition(from) || !detail::FinitePosition(to)) {
        throw std::invalid_argument("Invalid navigation trace position.");
    }
    const auto start = GridPoint(layout_, from), end = GridPoint(layout_, to);
    const double padding = double(radius) / layout_.CellSize;
    const double maxX = layout_.Width - padding, maxZ = layout_.Depth - padding;
    if (start.X < padding || start.Z < padding || start.X > maxX || start.Z > maxZ) {
        return NavigationBlock{PointAt(from, to, 0, layout_.Origin.Y), NavigationBlockKind::Boundary};
    }

    const Point delta{end.X - start.X, end.Z - start.Z};
    double closest = 1;
    std::optional<NavigationBlockKind> kind;
    if (end.X < padding || end.Z < padding || end.X > maxX || end.Z > maxZ) {
        double enter = 0;
        ClipAxis(start.X, delta.X, padding, maxX, enter, closest);
        ClipAxis(start.Z, delta.Z, padding, maxZ, enter, closest);
        kind = NavigationBlockKind::Boundary;
    }
    const Point clipped{start.X + closest * delta.X, start.Z + closest * delta.Z};
    const int firstX = std::max(0, static_cast<int>(std::ceil(std::min(start.X, clipped.X) - padding)) - 1);
    const int firstZ = std::max(0, static_cast<int>(std::ceil(std::min(start.Z, clipped.Z) - padding)) - 1);
    const int lastX = std::min(layout_.Width - 1, static_cast<int>(std::floor(std::max(start.X, clipped.X) + padding)));
    const int lastZ = std::min(layout_.Depth - 1, static_cast<int>(std::floor(std::max(start.Z, clipped.Z) + padding)));
    for (int z = firstZ; z <= lastZ; ++z) {
        for (int x = firstX; x <= lastX; ++x) {
            const auto& cell = cells_[static_cast<std::size_t>(z * layout_.Width + x)];
            if (!cell.Solid && (!includeTransient || !cell.Transient)) { continue; }
            double enter = 0, leave = closest;
            if (!ClipAxis(start.X, delta.X, x - padding, x + 1 + padding, enter, leave) ||
                !ClipAxis(start.Z, delta.Z, z - padding, z + 1 + padding, enter, leave)) { continue; }
            if (!kind || enter < closest || (cell.Solid && *kind == NavigationBlockKind::Transient)) {
                closest = enter;
                kind = cell.Solid ? NavigationBlockKind::Solid : NavigationBlockKind::Transient;
            }
        }
    }
    if (!kind) { return std::nullopt; }
    return NavigationBlock{PointAt(from, to, closest, layout_.Origin.Y), *kind};
}

NavigationPath NavigationGrid::FindPath(Vec3 start, Vec3 goal, float radius) const {
    detail::NavigationSearch search(*this, start, goal, radius);
    while (!search.Done()) { search.Advance(*this, 1024); }
    return search.TakePath();
}

namespace detail {

bool FinitePosition(Vec3 p) {
    return std::isfinite(p.X) && std::isfinite(p.Y) && std::isfinite(p.Z);
}

void ValidateNavigationRadius(const NavigationLayout& layout, float radius) {
    if (!std::isfinite(radius) || radius < 0 || radius > 16 * layout.CellSize) {
        throw std::invalid_argument("Invalid navigation radius.");
    }
}

Vec3 CellCenter(const NavigationLayout& layout, int x, int z) {
    return {static_cast<float>(layout.Origin.X + (x + 0.5) * layout.CellSize), layout.Origin.Y,
            static_cast<float>(layout.Origin.Z + (z + 0.5) * layout.CellSize)};
}

double DistanceXZ(Vec3 from, Vec3 to) {
    return std::hypot(double(to.X) - from.X, double(to.Z) - from.Z);
}

bool NavigationSearch::Candidate::operator<(const Candidate& other) const noexcept {
    return std::tuple(Cost + Remaining, Remaining, Index) >
           std::tuple(other.Cost + other.Remaining, other.Remaining, other.Index);
}

NavigationSearch::NavigationSearch(const NavigationGrid& grid, Vec3 start, Vec3 goal, float radius)
    : width_(grid.Layout().Width), start_(start), goal_(goal), radius_(radius) {
    const auto& layout = grid.Layout();
    ValidateNavigationRadius(layout, radius);
    start_.Y = goal_.Y = layout.Origin.Y;
    const auto cell = [&](Vec3 point) {
        const auto p = GridPoint(layout, point);
        return std::pair(std::min(static_cast<int>(p.X), layout.Width - 1),
                         std::min(static_cast<int>(p.Z), layout.Depth - 1));
    };
    if (!FinitePosition(start) || grid.Trace(start_, start_, radius, false)) {
        path_.Status = NavigationPathStatus::InvalidStart;
        return;
    }
    if (!FinitePosition(goal) || grid.Trace(goal_, goal_, radius, false)) {
        path_.Status = NavigationPathStatus::InvalidGoal;
        return;
    }

    const auto [sx, sz] = cell(start_);
    const auto [gx, gz] = cell(goal_);
    if (sx == gx && sz == gz && !grid.Trace(start_, goal_, radius, false)) {
        path_ = {NavigationPathStatus::Found, {goal_}};
        return;
    }
    if (grid.Trace(start_, CellCenter(layout, sx, sz), radius, false)) {
        path_.Status = NavigationPathStatus::InvalidStart;
        return;
    }
    if (grid.Trace(CellCenter(layout, gx, gz), goal_, radius, false)) {
        path_.Status = NavigationPathStatus::InvalidGoal;
        return;
    }

    startIndex_ = sz * width_ + sx;
    goalIndex_ = gz * width_ + gx;
    nodes_.resize(static_cast<std::size_t>(width_ * layout.Depth));
    nodes_[startIndex_].Cost = 0;
    open_.push({startIndex_, 0, Heuristic(startIndex_)});
    done_ = false;
}

int NavigationSearch::Heuristic(int index) const {
    const int dx = std::abs(index % width_ - goalIndex_ % width_);
    const int dz = std::abs(index / width_ - goalIndex_ / width_);
    return 10 * std::max(dx, dz) + 4 * std::min(dx, dz);
}

unsigned NavigationSearch::Advance(const NavigationGrid& grid, unsigned budget) {
    constexpr std::array offsets{std::pair{1, 0}, std::pair{0, 1}, std::pair{-1, 0}, std::pair{0, -1},
                                 std::pair{1, 1}, std::pair{-1, 1}, std::pair{-1, -1}, std::pair{1, -1}};
    const auto& layout = grid.Layout();
    unsigned used = 0;
    while (!done_ && !open_.empty() && used < budget) {
        const auto [index, cost, remaining] = open_.top();
        open_.pop();
        ++used;
        if (cost != nodes_[index].Cost) { continue; }
        if (index == goalIndex_) { Finish(layout); break; }
        const int x = index % width_, z = index / width_;
        const auto from = CellCenter(layout, x, z);
        for (const auto& [dx, dz] : offsets) {
            const int nx = x + dx, nz = z + dz;
            if (nx < 0 || nx >= width_ || nz < 0 || nz >= layout.Depth) { continue; }
            const int next = nz * width_ + nx, nextCost = cost + (dx && dz ? 14 : 10);
            if (nodes_[next].Cost >= 0 && nodes_[next].Cost <= nextCost) { continue; }
            if (grid.Trace(from, CellCenter(layout, nx, nz), radius_, false)) { continue; }
            nodes_[next] = {nextCost, index};
            open_.push({next, nextCost, Heuristic(next)});
        }
    }
    if (open_.empty()) { done_ = true; }
    return used;
}

void NavigationSearch::Finish(const NavigationLayout& layout) {
    path_.Status = NavigationPathStatus::Found;
    auto center = CellCenter(layout, goalIndex_ % width_, goalIndex_ / width_);
    if (DistanceXZ(center, goal_) > 0) { path_.Waypoints.push_back(goal_); }
    for (int index = goalIndex_; index != -1; index = nodes_[index].Parent) {
        center = CellCenter(layout, index % width_, index / width_);
        if (index != startIndex_ || DistanceXZ(center, start_) > 0) { path_.Waypoints.push_back(center); }
    }
    if (path_.Waypoints.empty()) { path_.Waypoints.push_back(goal_); }
    std::ranges::reverse(path_.Waypoints);
    done_ = true;
}

} // namespace detail
} // namespace lv
