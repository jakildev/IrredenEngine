// The sun-shadow source face index probe: it replaces a stale capture when it
// cannot run, touches no GPU resource in a disabled mode, and reads the baked
// index back after a pending GPU clear.

#include <gtest/gtest.h>

#include "common/headless_gpu.hpp"

#include <irreden/entity/entity_manager.hpp>
#include <irreden/ir_math.hpp>
#include <irreden/render/buffer.hpp>
#include <irreden/render/ir_render_enums.hpp>
#include <irreden/render/ir_render_types.hpp>
#include <irreden/render/render_device.hpp>
#include <irreden/render/shader.hpp>
#include <irreden/render/sun_shadow_probe.hpp>

#include <array>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <memory>
#include <sstream>
#include <string>
#include <vector>

namespace {

struct C_SunProbeFixture {};

class SunProbeFixture {
  public:
    SunProbeFixture()
        : path_(
              std::filesystem::temp_directory_path() /
              ("ir-sun-index-" +
               std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()) + ".csv")
          ) {}

    ~SunProbeFixture() {
        std::error_code error;
        std::filesystem::remove(path_, error);
    }

    IRSystem::System<IRSystem::BAKE_SUN_SHADOW_MAP> &registerBake() {
        const auto id =
            IRSystem::createSystem<C_SunProbeFixture>("SunProbeFixture", [](C_SunProbeFixture &) {
            });
        IRSystem::getSystemManager().recordEngineSystemId(IRSystem::BAKE_SUN_SHADOW_MAP, id);
        auto params = std::make_unique<IRSystem::System<IRSystem::BAKE_SUN_SHADOW_MAP>>();
        auto &result = *params;
        IRSystem::setSystemParams(id, std::move(params));
        return result;
    }

    std::string contents() const {
        std::ifstream input(path_);
        return {std::istreambuf_iterator<char>(input), std::istreambuf_iterator<char>()};
    }

    void seedActiveFile() const {
        std::ofstream(path_) << "# active=1\n";
    }

    const std::filesystem::path path_;

  private:
    IREntity::EntityManager m_entities;
    IRSystem::SystemManager m_systems;
};

TEST(SunShadowProbeTest, MissingSystemReplacesStaleActiveCapture) {
    SunProbeFixture probe;
    probe.seedActiveFile();
    EXPECT_FALSE(IRPrefab::SunShadow::writeSourceFaceIndexProbe(probe.path_.string()));
    EXPECT_EQ(probe.contents(), "# active=0\n");
}

TEST(SunShadowProbeTest, DisabledModesDoNotAccessUnboundGpuResources) {
    SunProbeFixture probe;
    auto &bake = probe.registerBake();
    ASSERT_EQ(IRSystem::findSystem(IRSystem::BAKE_SUN_SHADOW_MAP), 0u);
    for (bool finiteCoverage : {false, true}) {
        SCOPED_TRACE(finiteCoverage);
        bake.frameUsesFiniteCoverage_ = finiteCoverage;
        bake.frameData_.shadowsEnabled_ = finiteCoverage ? 0 : 1;
        probe.seedActiveFile();
        EXPECT_FALSE(IRPrefab::SunShadow::writeSourceFaceIndexProbe(probe.path_.string()));
        EXPECT_EQ(probe.contents(), "# active=0\n");
    }
}

TEST(SunShadowProbeTest, UnwritablePathFailsBeforeGpuAccess) {
    SunProbeFixture probe;
    auto &bake = probe.registerBake();
    bake.frameUsesFiniteCoverage_ = true;
    bake.frameData_.shadowsEnabled_ = 1;
    probe.seedActiveFile();
    EXPECT_FALSE(
        IRPrefab::SunShadow::writeSourceFaceIndexProbe((probe.path_ / "child.csv").string())
    );
    EXPECT_EQ(probe.contents(), "# active=1\n");
}

#if defined(IR_GRAPHICS_METAL) || defined(IR_GRAPHICS_OPENGL)
using SunProbeGpuTest = IRTest::HeadlessGpuTest;
TEST_F(SunProbeGpuTest, SourceFaceProbeReadsPendingGpuClearAndTileBoundaries) {
    using namespace IRRender;
    namespace Shadow = IRPrefab::SunShadow;
    SunProbeFixture probe;
    auto &bake = probe.registerBake();
    std::vector<std::uint32_t> seed(Shadow::kSourceFaceBufferWords, 0xDEADBEEFu);
    // The allocator's capacity word addresses every tail offset on Metal.
    seed[Shadow::kSourceFaceCapacityOffset] = Shadow::kSourceFaceCapacity;
    Buffer depth(seed.data(), seed.size() * sizeof(std::uint32_t), BUFFER_STORAGE_DYNAMIC);
    FrameDataSun frame{};
    frame.sunBasisU_ = IRMath::vec4(0.125f, 0.25f, 0.5f, 0.0f);
    frame.sunBasisV_ = IRMath::vec4(-0.5f, 0.0f, 0.25f, 0.0f);
    frame.cascadeOriginUV_0_ = IRMath::vec2(-3, 5);
    frame.cascadeTexelSize_0_ = IRMath::vec2(0.25f, 0.5f);
    frame.cascadeOriginUV_1_ = IRMath::vec2(11, -7);
    frame.cascadeTexelSize_1_ = IRMath::vec2(1, 2);
    Buffer uniform(&frame, sizeof(frame), BUFFER_STORAGE_DYNAMIC);
    bake.sunShadowDepthMap_ = &depth;
    bake.sunShadowFrameDataBuf_ = &uniform;
    bake.frameUsesFiniteCoverage_ = true;
    bake.frameData_.shadowsEnabled_ = 1;
    bake.frameData_.sunBasisU_ = IRMath::vec4(9.0f);

    const std::string shaderPath =
        std::string(IR_TEST_RENDER_SHADER_DIR) + "/c_clear_sun_shadow_map.glsl";
    ShaderProgram clear{std::vector{ShaderStage{shaderPath.c_str(), ShaderType::COMPUTE}}};
    depth.bindBase(BufferTarget::SHADER_STORAGE, kBufferIndex_SunShadowDepthMap);
    clear.use();
    device()->dispatchCompute(64, 128, 1);
    // The capture helper owns the synchronization of this pending GPU write.
    ASSERT_TRUE(Shadow::writeSourceFaceIndexProbe(probe.path_.string(), true));
    const std::string cleared = probe.contents();
    EXPECT_NE(cleared.find("# active=1\n"), std::string::npos);
    EXPECT_NE(cleared.find("# geometry_records_captured=0\n"), std::string::npos);
    EXPECT_EQ(cleared.find("# geometry_record_0="), std::string::npos);
    ASSERT_NE(cleared.find("# face_records_requested=0\n"), std::string::npos);
    EXPECT_NE(cleared.find("# spill_nodes_requested=0\n"), std::string::npos);
    EXPECT_NE(cleared.find("# tile_capacity=256\n"), std::string::npos);
    std::vector<std::uint32_t> heads(Shadow::kSourceFaceTileCount);
    depth.getSubData(
        Shadow::kSourceFaceSpillHeadOffset * sizeof(std::uint32_t),
        heads.size() * sizeof(std::uint32_t),
        heads.data()
    );
    for (const auto head : heads)
        EXPECT_EQ(head, 0xFFFFFFFFu);
    std::uint32_t staleNode = 0;
    depth.getSubData(
        Shadow::kSourceFaceSpillNodeOffset * sizeof(std::uint32_t),
        sizeof(staleNode),
        &staleNode
    );
    EXPECT_EQ(staleNode, 0xDEADBEEFu);
    std::istringstream rows(cleared);
    std::string line;
    std::size_t tileRows = 0;
    while (std::getline(rows, line)) {
        if (line.empty() || line[0] == '#' || line.starts_with("cascade,"))
            continue;
        std::istringstream row(line);
        unsigned cascade, x, y, count, complete;
        char separator;
        ASSERT_TRUE(
            bool(
                row >> cascade >> separator >> x >> separator >> y >> separator >> count >>
                separator >> complete
            )
        );
        ASSERT_EQ(count, 0u);
        ASSERT_EQ(complete, 1u);
        ++tileRows;
    }
    EXPECT_EQ(tileRows, Shadow::kSourceFaceTileCount);

    const std::uint32_t requested = 257u;
    const std::uint32_t completeCount = 256u;
    depth.subData(
        Shadow::kSourceFaceHeaderOffset * sizeof(std::uint32_t),
        sizeof(requested),
        &requested
    );
    depth.subData(
        Shadow::kSourceFaceTileOffset * sizeof(std::uint32_t),
        sizeof(completeCount),
        &completeCount
    );
    const auto lastTile =
        Shadow::kSourceFaceTileOffset +
        (Shadow::kSourceFaceTileCount - 1u) * (Shadow::kSourceFaceTileCapacity + 1u);
    depth.subData(lastTile * sizeof(std::uint32_t), sizeof(requested), &requested);
    ASSERT_TRUE(Shadow::writeSourceFaceIndexProbe(probe.path_.string()));
    const std::string captured = probe.contents();
    EXPECT_NE(captured.find("# face_records_requested=257\n"), std::string::npos);
    EXPECT_NE(captured.find("# basis_u=0.125,0.25,0.5\n"), std::string::npos);
    EXPECT_NE(captured.find("# basis_v=-0.5,0,0.25\n"), std::string::npos);
    EXPECT_NE(captured.find("\n0,0,0,256,1,-3,5,-1,9,0\n"), std::string::npos);
    EXPECT_NE(captured.find("\n0,127,127,0,1,251,513,253,517,0\n"), std::string::npos);
    EXPECT_NE(captured.find("\n1,0,0,0,1,11,-7,19,9,0\n"), std::string::npos);
    EXPECT_NE(captured.find("\n1,127,127,257,0,1027,2025,1035,2041,0\n"), std::string::npos);
    EXPECT_EQ(captured.find("# geometry_version="), std::string::npos);

    const std::uint32_t lostCount = completeCount | Shadow::kSourceFaceTileRecordLost;
    depth.subData(
        Shadow::kSourceFaceTileOffset * sizeof(std::uint32_t),
        sizeof(lostCount),
        &lostCount
    );
    ASSERT_TRUE(Shadow::writeSourceFaceIndexProbe(probe.path_.string()));
    const std::string lost = probe.contents();
    EXPECT_NE(lost.find("\n0,0,0,256,0,-3,5,-1,9,1\n"), std::string::npos);

    const std::uint32_t recordCount = 1;
    const std::array<std::uint32_t, Shadow::kSourceFaceRecordWords> record{
        0x80000000u,
        0x3F800000u,
        0xC0000000u,
        0x00000001u,
        0x7F7FFFFFu,
        0x3F000000u,
        0u,
        0xBF800000u,
        0x40400000u,
        0u
    };
    depth.subData(
        Shadow::kSourceFaceHeaderOffset * sizeof(std::uint32_t),
        sizeof(recordCount),
        &recordCount
    );
    depth.subData(
        Shadow::kSourceFaceRecordOffset * sizeof(std::uint32_t),
        sizeof(record),
        record.data()
    );
    ASSERT_TRUE(Shadow::writeSourceFaceIndexProbe(probe.path_.string(), true));
    const auto geometry = probe.contents();
    EXPECT_NE(geometry.find("# geometry_version=1\n"), std::string::npos);
    EXPECT_NE(geometry.find("# geometry_records_captured=1\n"), std::string::npos);
    EXPECT_NE(geometry.find("# geometry_record_words=10\n"), std::string::npos);
    EXPECT_NE(
        geometry.find(
            "# "
            "geometry_record_0=2147483648,1065353216,3221225472,1,2139095039,1056964608,0,"
            "3212836864,1077936128,0\n"
        ),
        std::string::npos
    );
    EXPECT_EQ(geometry.find("# geometry_record_1="), std::string::npos);
    const auto exhausted = Shadow::kSourceFaceCapacity + 1u;
    depth.subData(
        Shadow::kSourceFaceHeaderOffset * sizeof(std::uint32_t),
        sizeof(exhausted),
        &exhausted
    );
    ASSERT_TRUE(Shadow::writeSourceFaceIndexProbe(probe.path_.string(), true));
    const auto partial = probe.contents();
    EXPECT_NE(partial.find("# face_records_requested=65537\n"), std::string::npos);
    EXPECT_NE(partial.find("# geometry_records_captured=65536\n"), std::string::npos);
    EXPECT_NE(partial.find("# geometry_record_65535="), std::string::npos);
    EXPECT_EQ(partial.find("# geometry_record_65536="), std::string::npos);
}
#endif

} // namespace
