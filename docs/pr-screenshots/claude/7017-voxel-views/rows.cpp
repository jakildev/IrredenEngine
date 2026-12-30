#include <irreden/ir_system.hpp>
#include <irreden/job/job_manager.hpp>
#include <irreden/voxel/systems/system_update_voxel_set_children.hpp>
#include <irreden/render/systems/system_fog_reveal_eval.hpp>
#include <chrono>
#include <iostream>
#include <numeric>

int main() {
    using namespace IRComponents;
    using namespace VoxelReserved;
    using Clock = std::chrono::steady_clock;
    constexpr int n = 1000000;
    IRJob::JobManager jobs(10);
    if (IRJob::workerCount() != 10)
        return 1;
    IREntity::EntityManager manager;
    const auto canvas = IREntity::createEntity(C_VoxelPool{ivec3(n, 1, 1)});
    auto &pool = IREntity::getComponent<C_VoxelPool>(canvas);
    std::vector<IREntity::EntityId> ids(n);
    std::iota(ids.begin(), ids.end(), 2);
    std::vector<C_WorldTransform> transforms(n);
    std::vector<C_FogRevealed> reveals(n);
    std::vector<C_VoxelSetNew> sets;
    sets.reserve(n);
    for (int i = 0; i < n; ++i) {
        sets.emplace_back(ivec3(1), Color{20, 30, 40, 255}, false, canvas);
        sets.back().ownerEntityId_ = ids[i];
        transforms[i].translation_ = vec3(i + 1, 2, 3);
        reveals[i].shown_ = true;
        if (pool.getColors()[i].reserved_ & kFogCarrierMask)
            return 2;
    }
    IRSystem::System<IRSystem::UPDATE_VOXEL_SET_CHILDREN> pos;
    IRSystem::System<IRSystem::FOG_REVEAL_EVAL> fog;
    pos.activePool_ = fog.activePool_ = &pool;
    pos.activeCanvas_ = fog.activeCanvas_ = canvas;
    pos.pendingByWorker_.resize(11);
    fog.settings_.staggerPeriod_ = fog.settings_.windowPeriod_ = 1;
    const IREntity::Archetype dynamic{};
    for (int i = -10; i < 40; ++i) {
        for (auto &v : pos.pendingByWorker_)
            v.clear();
        auto start = Clock::now();
        pos.tick(dynamic, ids, sets, transforms);
        auto end = Clock::now();
        auto ns = std::chrono::duration_cast<std::chrono::nanoseconds>(end - start).count();
        size_t writes = 0;
        for (auto &v : pos.pendingByWorker_)
            for (auto &r : v)
                writes += r.count_;
        if (writes != n)
            return 3;
        fog.pending_.reset(n);
        fog.stamped_.reset(n);
        fog.evaluatedByWorker_.assign(11, 0);
        fog.restampedByWorker_.assign(11, 0);
        start = Clock::now();
        fog.tick(dynamic, ids, reveals, transforms, sets);
        end = Clock::now();
        fog.endTick();
        if (fog.evaluatedSubjectsLastUpdate_ != n ||
            fog.restampedVoxelsLastFrame_ != (i == -10 ? n : 0))
            return 4;
        if (i == -10)
            for (const auto &v : pool.getColors())
                if ((v.reserved_ & kFogCarrierMask) != (kFogBody | (255u << kFogBodyFactorShift)))
                    return 5;
        if (i >= 0)
            std::cout << "PASS " << ns << " "
                      << std::chrono::duration_cast<std::chrono::nanoseconds>(end - start).count()
                      << " " << writes << " " << fog.evaluatedSubjectsLastUpdate_ << " "
                      << fog.restampedVoxelsLastFrame_ << "\n";
    }
    long long sum = 0;
    for (auto &v : pool.getPositionGlobals())
        sum += static_cast<long long>(v.pos_.x);
    std::cout << "ROWS " << sizeof(C_VoxelSetNew) << " " << sum << " " << n << "\n";
    return sum == 500000500000LL ? 0 : 6;
}
