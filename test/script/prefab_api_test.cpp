#include <gtest/gtest.h>

#include <irreden/common/components/component_static_lua.hpp>
#include <irreden/math/sdf.hpp>

#include <irreden/asset/rig_format.hpp>
#include <irreden/asset/voxel_set_format.hpp>
#include <irreden/common/components/component_auto_spin.hpp>
#include <irreden/common/components/component_auto_spin_lua.hpp>
#include <irreden/entity/components/component_local_transform.hpp>
#include <irreden/common/components/component_rotation_mode.hpp>
#include <irreden/ir_entity.hpp>
#include <irreden/ir_render.hpp>
#include <irreden/utility/file_utils.hpp>
#include <irreden/render/components/component_entity_canvas.hpp>
#include <irreden/render/components/component_zoom_level.hpp>
#include <irreden/render/components/component_zoom_level_lua.hpp>
#include <irreden/script/lua_script.hpp>
#include <irreden/script/prefab_api.hpp>
#include <irreden/script/prefab_component_factory.hpp>
#include <irreden/voxel/components/component_bind_points.hpp>
#include <irreden/voxel/components/component_joint_hierarchy.hpp>
#include <irreden/voxel/components/component_shape_descriptor.hpp>
#include <irreden/render/components/component_voxel.hpp>
#include <irreden/voxel/components/component_voxel_set.hpp>

#include <voxel_editor/entity_scene.hpp>

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <stdexcept>
#include <string>
#include <vector>

namespace {

using IRMath::vec3;
using IRMath::vec4;

constexpr const char *kTmpDir = "/tmp";

struct PrefabFiles {
    std::string voxel_path_;
    std::string rig_dir_;
    std::string rig_name_;
    std::string prefab_path_;
};

// Structurally mirrors `IRComponents::BindPointRuntime` (uint32 boneId, vec3
// offset, vec4 rotation) without being one — a decoy usertype whose member
// NAMES and TYPES happen to match what the bind-point-override reader looks
// up. Used to prove `kv.second.is<sol::table>()` (TRUE for userdata) admits
// wrong-typed userdata into the override reader and lets it silently apply
// bogus field values, as opposed to a userdata with no matching members
// (which the reader's per-field `sol::optional` skips either way). A separate
// `vec4`-into-`vec3FromLua` case covers the same shape.
struct DecoyBindPointOverride {
    std::uint32_t boneId_ = 42;
    IRMath::vec3 offset_{5.0f, 6.0f, 7.0f};
    IRMath::vec4 rotation_{0.0f, 0.0f, 0.0f, 1.0f};
};

// Build a 3-shape `.vxs` + 2-joint `.rig` + matching prefab Lua on disk,
// pointing the prefab at the absolute paths. Returns the artifact set so
// individual tests can address subsets.
PrefabFiles writeFixtureSet(const std::string &tag, const std::string &prefabBody) {
    PrefabFiles f;
    f.voxel_path_ = std::string{kTmpDir} + "/prefab_test_" + tag + ".vxs";
    f.rig_dir_ = kTmpDir;
    f.rig_name_ = "prefab_test_" + tag;
    f.prefab_path_ = std::string{kTmpDir} + "/prefab_test_" + tag + ".prefab.lua";

    // Tiny shape group — 1 box primitive, default everything.
    std::vector<IRAsset::ShapeRecord> shapes(1);
    shapes[0].shapeTypeId_ = 0;
    shapes[0].params_ = vec4(1.0f, 1.0f, 1.0f, 0.0f);
    IRAsset::saveShapeGroup(f.voxel_path_, shapes);

    // 2-joint rig with deterministic translations.
    IRAsset::Rig rig;
    rig.joints_.resize(2);
    rig.joints_[0].translation_ = vec4(1.0f, 2.0f, 3.0f, 0.0f);
    rig.joints_[0].parentIndex_ = 0;
    rig.joints_[0].name_ = "root";
    rig.joints_[1].translation_ = vec4(4.0f, 5.0f, 6.0f, 0.0f);
    rig.joints_[1].parentIndex_ = 0;
    rig.joints_[1].name_ = "tip";
    IRAsset::saveRig(f.rig_name_, f.rig_dir_, rig);

    // Prefab Lua — write the supplied body verbatim, plus a return.
    std::ofstream out(f.prefab_path_);
    out << prefabBody;

    return f;
}

class PrefabApi : public testing::Test {
  protected:
    PrefabApi() {
        m_lua.bindLuaDrivenEcs();
        // vec3 / vec4 are bound per-creation (see creations/demos/default/
        // lua_bindings.cpp); bind a minimal version here so tests can
        // construct them in Lua bodies and read return-value fields.
        m_lua.lua().new_usertype<IRMath::vec3>(
            "vec3",
            sol::constructors<IRMath::vec3(float, float, float)>(),
            "x",
            &IRMath::vec3::x,
            "y",
            &IRMath::vec3::y,
            "z",
            &IRMath::vec3::z
        );
        m_lua.lua().new_usertype<IRMath::vec4>(
            "vec4",
            sol::constructors<IRMath::vec4(float, float, float, float)>(),
            "x",
            &IRMath::vec4::x,
            "y",
            &IRMath::vec4::y,
            "z",
            &IRMath::vec4::z,
            "w",
            &IRMath::vec4::w
        );
        IRPrefab::Prefab::clearPrefabs();
        IRPrefab::Prefab::clearComponentFactories();
    }

    ~PrefabApi() override {
        IRPrefab::Prefab::clearPrefabs();
        IRPrefab::Prefab::clearComponentFactories();
    }

    void expectSetRotationModeRejected(IREntity::EntityId entity, const char *body) {
        m_lua.lua()["mode_switch_entity"] = IRScript::LuaEntity{entity};
        auto result = m_lua.lua().safe_script(body, sol::script_pass_on_error);
        EXPECT_FALSE(result.valid());
    }

    IRScript::LuaScript m_lua;
    IREntity::EntityManager m_entity_manager;
};

class PrefabWriter : public PrefabApi {};

// Build a rig fixture extended with two named bind points: "root" on joint 0
// with offset (10, 0, 0), and "tip" on joint 1 with offset (0, 0, 1). The
// joint chain remains the same shape as `writeFixtureSet` (joint 0 at
// translation (1,2,3); joint 1 child of 0 at translation (4,5,6); identity
// rotations).
PrefabFiles writeBindPointFixtureSet(const std::string &tag, const std::string &prefabBody) {
    PrefabFiles f;
    f.voxel_path_ = std::string{kTmpDir} + "/prefab_test_" + tag + ".vxs";
    f.rig_dir_ = kTmpDir;
    f.rig_name_ = "prefab_test_" + tag;
    f.prefab_path_ = std::string{kTmpDir} + "/prefab_test_" + tag + ".prefab.lua";

    std::vector<IRAsset::ShapeRecord> shapes(1);
    shapes[0].shapeTypeId_ = 0;
    shapes[0].params_ = vec4(1.0f, 1.0f, 1.0f, 0.0f);
    IRAsset::saveShapeGroup(f.voxel_path_, shapes);

    IRAsset::Rig rig;
    rig.joints_.resize(2);
    rig.joints_[0].translation_ = vec4(1.0f, 2.0f, 3.0f, 0.0f);
    rig.joints_[0].parentIndex_ = 0;
    rig.joints_[0].name_ = "root";
    rig.joints_[1].translation_ = vec4(4.0f, 5.0f, 6.0f, 0.0f);
    rig.joints_[1].parentIndex_ = 0;
    rig.joints_[1].name_ = "tip_joint";

    rig.bindPoints_.resize(2);
    rig.bindPoints_[0].boneId_ = 0;
    rig.bindPoints_[0].offset_ = vec3(10.0f, 0.0f, 0.0f);
    rig.bindPoints_[0].name_ = "root";
    rig.bindPoints_[1].boneId_ = 1;
    rig.bindPoints_[1].offset_ = vec3(0.0f, 0.0f, 1.0f);
    rig.bindPoints_[1].name_ = "tip";

    IRAsset::saveRig(f.rig_name_, f.rig_dir_, rig);

    std::ofstream out(f.prefab_path_);
    out << prefabBody;

    return f;
}

// ---- registry round-trip --------------------------------------------------

TEST_F(PrefabApi, RegisterAndLookup) {
    IRPrefab::Prefab::registerPrefab("ant", "/tmp/ant.prefab.lua");
    auto p = IRPrefab::Prefab::prefabPath("ant");
    ASSERT_TRUE(p.has_value());
    EXPECT_EQ(*p, "/tmp/ant.prefab.lua");

    // Unknown id surfaces as nullopt rather than crashing.
    EXPECT_FALSE(IRPrefab::Prefab::prefabPath("missing").has_value());
}

TEST_F(PrefabApi, RegisterOverwrite) {
    IRPrefab::Prefab::registerPrefab("ant", "/tmp/v1.lua");
    IRPrefab::Prefab::registerPrefab("ant", "/tmp/v2.lua");
    EXPECT_EQ(*IRPrefab::Prefab::prefabPath("ant"), "/tmp/v2.lua");
}

TEST_F(PrefabApi, LuaRegisterBinding) {
    auto &lua = m_lua.lua();
    auto result = lua.safe_script(
        R"(Prefab.register("via_lua", "/tmp/via_lua.lua"))",
        sol::script_pass_on_error
    );
    ASSERT_TRUE(result.valid()) << result.get<sol::error>().what();
    auto p = IRPrefab::Prefab::prefabPath("via_lua");
    ASSERT_TRUE(p.has_value());
    EXPECT_EQ(*p, "/tmp/via_lua.lua");
}

// ---- schema validation ----------------------------------------------------

TEST_F(PrefabApi, SpawnRejectsUnregisteredId) {
    auto r = IRPrefab::Prefab::spawnPrefab(m_lua, "nope", vec3(0.0f));
    EXPECT_EQ(r.entity_, IREntity::kNullEntity);
    EXPECT_FALSE(r.error_.empty());
}

TEST_F(PrefabApi, SpawnRejectsMissingPrefabVersion) {
    PrefabFiles f =
        writeFixtureSet("missing_version", "return { voxel_ref = '/tmp/whatever.vxs' }\n");
    IRPrefab::Prefab::registerPrefab("p", f.prefab_path_);
    auto r = IRPrefab::Prefab::spawnPrefab(m_lua, "p", vec3(0.0f));
    EXPECT_EQ(r.entity_, IREntity::kNullEntity);
    EXPECT_NE(r.error_.find("prefab_version"), std::string::npos) << r.error_;
}

TEST_F(PrefabApi, SpawnRejectsFutureSchemaVersion) {
    PrefabFiles f = writeFixtureSet("future_version", "return { prefab_version = 99 }\n");
    IRPrefab::Prefab::registerPrefab("p", f.prefab_path_);
    auto r = IRPrefab::Prefab::spawnPrefab(m_lua, "p", vec3(0.0f));
    EXPECT_EQ(r.entity_, IREntity::kNullEntity);
    EXPECT_NE(r.error_.find("99"), std::string::npos) << r.error_;
}

TEST_F(PrefabApi, SpawnRejectsNonTableReturn) {
    PrefabFiles f = writeFixtureSet("non_table_return", "return 42\n");
    IRPrefab::Prefab::registerPrefab("p", f.prefab_path_);
    auto r = IRPrefab::Prefab::spawnPrefab(m_lua, "p", vec3(0.0f));
    EXPECT_EQ(r.entity_, IREntity::kNullEntity);
    EXPECT_NE(r.error_.find("did not return a table"), std::string::npos) << r.error_;
}

// `root.is<sol::table>()` reads TRUE for userdata, so a table-first guard
// admits a prefab file that returns a vec3/vec4 userdata instead of a real
// table. The guard must check the exact Lua type before indexing
// `prefab_version`; ASSERT_NO_THROW makes type confusion a test failure.
TEST_F(PrefabApi, SpawnRejectsUserdataReturn) {
    PrefabFiles f = writeFixtureSet("userdata_return", "return vec3.new(1, 2, 3)\n");
    IRPrefab::Prefab::registerPrefab("p", f.prefab_path_);
    IRPrefab::Prefab::SpawnResult r;
    ASSERT_NO_THROW(r = IRPrefab::Prefab::spawnPrefab(m_lua, "p", vec3(0.0f)));
    EXPECT_EQ(r.entity_, IREntity::kNullEntity);
    EXPECT_NE(r.error_.find("did not return a table"), std::string::npos) << r.error_;
}

// ---- Lua binding: position-argument validation ----------------------------

// `Prefab.spawn` promises nil + an error string for a position that is neither
// a vec3 userdata nor a table. `is<sol::table>()` answers TRUE for userdata, so
// a table-first guard admits EVERY userdata: a `vec4` sails past it into
// `vec3FromLua`, which reads x/y/z off the wrong vector through this fixture's
// registered `__index` and spawns at (1,2,3) reporting no error at all. Assert
// the message AND that the accepted shapes still spawn — a guard that rejects
// vec3 too would satisfy the first half alone.
TEST_F(PrefabApi, LuaSpawnRejectsWrongVectorUserdataPosition) {
    PrefabFiles f = writeFixtureSet("lua_bad_pos", "return { prefab_version = 1 }\n");
    IRPrefab::Prefab::registerPrefab("p", f.prefab_path_);
    auto &lua = m_lua.lua();

    auto rejected = lua.safe_script(
        R"(local e, err = Prefab.spawn("p", vec4.new(1, 2, 3, 4))
           return tostring(e) .. "|" .. tostring(err))",
        sol::script_pass_on_error
    );
    ASSERT_TRUE(rejected.valid()) << sol::error{rejected}.what();
    const std::string outcome = rejected.get<std::string>();
    EXPECT_EQ(outcome.rfind("nil|", 0), 0u) << outcome;
    EXPECT_NE(outcome.find("position must be a vec3"), std::string::npos) << outcome;

    for (const char *accepted :
         {R"(local e, err = Prefab.spawn("p", vec3.new(7, 8, 9)); return tostring(err))",
          R"(local e, err = Prefab.spawn("p", {x = 7, y = 8, z = 9}); return tostring(err))",
          R"(local e, err = Prefab.spawn("p", {7, 8, 9}); return tostring(err))"}) {
        auto result = lua.safe_script(accepted, sol::script_pass_on_error);
        ASSERT_TRUE(result.valid()) << accepted << " raised: " << sol::error{result}.what();
        EXPECT_EQ(result.get<std::string>(), "nil") << accepted;
    }
}

// ---- happy path: minimum-viable spawn -------------------------------------

TEST_F(PrefabApi, SpawnAttachesPosition) {
    PrefabFiles f = writeFixtureSet("minimal", "return { prefab_version = 1 }\n");
    IRPrefab::Prefab::registerPrefab("p", f.prefab_path_);
    auto r = IRPrefab::Prefab::spawnPrefab(m_lua, "p", vec3(7.0f, 8.0f, 9.0f));
    ASSERT_NE(r.entity_, IREntity::kNullEntity) << r.error_;

    const auto &pos = IREntity::getComponent<IRComponents::C_LocalTransform>(r.entity_);
    EXPECT_FLOAT_EQ(pos.translation_.x, 7.0f);
    EXPECT_FLOAT_EQ(pos.translation_.y, 8.0f);
    EXPECT_FLOAT_EQ(pos.translation_.z, 9.0f);
}

// ---- voxel_ref load -------------------------------------------------------

TEST_F(PrefabApi, SpawnLoadsVoxelRef) {
    PrefabFiles f = writeFixtureSet(
        "voxel_ref",
        std::string{"return { prefab_version = 1, voxel_ref = '"} + std::string{kTmpDir} +
            "/prefab_test_voxel_ref.vxs' }\n"
    );
    IRPrefab::Prefab::registerPrefab("p", f.prefab_path_);
    auto r = IRPrefab::Prefab::spawnPrefab(m_lua, "p", vec3(0.0f));
    ASSERT_NE(r.entity_, IREntity::kNullEntity) << r.error_;
}

TEST_F(PrefabApi, SpawnRejectsBadVoxelRef) {
    PrefabFiles f = writeFixtureSet(
        "bad_voxel_ref",
        "return { prefab_version = 1, voxel_ref = '/tmp/does_not_exist.vxs' }\n"
    );
    IRPrefab::Prefab::registerPrefab("p", f.prefab_path_);
    auto r = IRPrefab::Prefab::spawnPrefab(m_lua, "p", vec3(0.0f));
    EXPECT_EQ(r.entity_, IREntity::kNullEntity);
    EXPECT_NE(r.error_.find("voxel_ref load failed"), std::string::npos) << r.error_;
}

// ---- rig_ref load → C_JointHierarchy attached -----------------------------

TEST_F(PrefabApi, SpawnLoadsRigRefAndAttachesJointHierarchy) {
    PrefabFiles f = writeFixtureSet(
        "rig_ref",
        std::string{"return { prefab_version = 1, rig_ref = '"} + std::string{kTmpDir} +
            "/prefab_test_rig_ref.rig' }\n"
    );
    IRPrefab::Prefab::registerPrefab("p", f.prefab_path_);
    auto r = IRPrefab::Prefab::spawnPrefab(m_lua, "p", vec3(0.0f));
    ASSERT_NE(r.entity_, IREntity::kNullEntity) << r.error_;

    const auto &hierarchy = IREntity::getComponent<IRComponents::C_JointHierarchy>(r.entity_);
    ASSERT_EQ(hierarchy.joints_.size(), 2u);
    EXPECT_FLOAT_EQ(hierarchy.joints_[0].translation_.x, 1.0f);
    EXPECT_FLOAT_EQ(hierarchy.joints_[1].translation_.x, 4.0f);
}

// ---- setup callback -------------------------------------------------------

TEST_F(PrefabApi, SetupCallbackReceivesEntity) {
    // Stash the entity id the setup function saw in a Lua global so the
    // test can read it back after spawn.
    PrefabFiles f = writeFixtureSet(
        "setup_callback",
        "g_setup_entity = nil\n"
        "return {\n"
        "  prefab_version = 1,\n"
        "  setup = function(entity)\n"
        "    g_setup_entity = entity\n"
        "  end,\n"
        "}\n"
    );
    IRPrefab::Prefab::registerPrefab("p", f.prefab_path_);
    auto r = IRPrefab::Prefab::spawnPrefab(m_lua, "p", vec3(0.0f));
    ASSERT_NE(r.entity_, IREntity::kNullEntity) << r.error_;

    auto &lua = m_lua.lua();
    sol::object stored = lua["g_setup_entity"];
    ASSERT_TRUE(stored.is<IRScript::LuaEntity>()) << "setup did not receive a LuaEntity userdata";
    EXPECT_EQ(stored.as<IRScript::LuaEntity>().entity, r.entity_);
}

TEST_F(PrefabApi, SetupNonFunctionRejected) {
    PrefabFiles f = writeFixtureSet(
        "setup_not_function",
        "return {\n"
        "  prefab_version = 1,\n"
        "  setup = 42,\n"
        "}\n"
    );
    IRPrefab::Prefab::registerPrefab("p", f.prefab_path_);
    auto r = IRPrefab::Prefab::spawnPrefab(m_lua, "p", vec3(0.0f));
    EXPECT_EQ(r.entity_, IREntity::kNullEntity);
    EXPECT_NE(r.error_.find("setup must be a function"), std::string::npos) << r.error_;
}

TEST_F(PrefabApi, SetupCallbackErrorSurfaced) {
    PrefabFiles f = writeFixtureSet(
        "setup_error",
        "return {\n"
        "  prefab_version = 1,\n"
        "  setup = function(entity) error('boom') end,\n"
        "}\n"
    );
    IRPrefab::Prefab::registerPrefab("p", f.prefab_path_);
    auto r = IRPrefab::Prefab::spawnPrefab(m_lua, "p", vec3(0.0f));
    EXPECT_EQ(r.entity_, IREntity::kNullEntity);
    EXPECT_NE(r.error_.find("setup callback failed"), std::string::npos) << r.error_;
}

// ---- voxel_ref SHAPES attachment ------------------------------------------

// Build a 3-record SHAPES `.vxs` with distinct offsets, shape types, and
// colors so the round-trip test can verify per-record attachment by
// inspecting each child entity.
PrefabFiles writeShapesFixture(const std::string &tag, const std::string &prefabBody) {
    PrefabFiles f;
    f.voxel_path_ = std::string{kTmpDir} + "/prefab_test_shapes_" + tag + ".vxs";
    f.rig_dir_ = kTmpDir;
    f.rig_name_ = "prefab_test_shapes_" + tag;
    f.prefab_path_ = std::string{kTmpDir} + "/prefab_test_shapes_" + tag + ".prefab.lua";

    std::vector<IRAsset::ShapeRecord> shapes(3);
    // BOX at (1, 0, 0), red
    shapes[0].shapeTypeId_ = static_cast<std::uint32_t>(IRRender::ShapeType::BOX);
    shapes[0].params_ = vec4(2.0f, 2.0f, 2.0f, 0.0f);
    shapes[0].color_ = IRMath::Color{255, 0, 0, 255};
    shapes[0].offset_ = IRMath::vec3(1.0f, 0.0f, 0.0f);
    // SPHERE at (0, 2, 0), green
    shapes[1].shapeTypeId_ = static_cast<std::uint32_t>(IRRender::ShapeType::SPHERE);
    shapes[1].params_ = vec4(1.5f, 0.0f, 0.0f, 0.0f);
    shapes[1].color_ = IRMath::Color{0, 255, 0, 255};
    shapes[1].offset_ = IRMath::vec3(0.0f, 2.0f, 0.0f);
    // CYLINDER at (0, 0, 3), blue
    shapes[2].shapeTypeId_ = static_cast<std::uint32_t>(IRRender::ShapeType::CYLINDER);
    shapes[2].params_ = vec4(0.5f, 4.0f, 0.0f, 0.0f);
    shapes[2].color_ = IRMath::Color{0, 0, 255, 255};
    shapes[2].offset_ = IRMath::vec3(0.0f, 0.0f, 3.0f);
    IRAsset::saveShapeGroup(f.voxel_path_, shapes);

    std::ofstream out(f.prefab_path_);
    out << prefabBody;
    return f;
}

TEST_F(PrefabApi, SpawnAttachesShapesAsChildren) {
    PrefabFiles f = writeShapesFixture(
        "attach",
        std::string{"return { prefab_version = 1, voxel_ref = '"} + std::string{kTmpDir} +
            "/prefab_test_shapes_attach.vxs' }\n"
    );
    IRPrefab::Prefab::registerPrefab("p", f.prefab_path_);
    auto r = IRPrefab::Prefab::spawnPrefab(m_lua, "p", vec3(10.0f, 20.0f, 30.0f));
    ASSERT_NE(r.entity_, IREntity::kNullEntity) << r.error_;

    // Collect every C_ShapeDescriptor + C_LocalTransform entity in the world.
    // The fixture starts with an empty manager, so these are exactly the
    // SHAPES children attached by spawn (the root entity owns
    // C_LocalTransform but no C_ShapeDescriptor).
    struct ChildSnapshot {
        IRMath::vec3 offset_;
        IRRender::ShapeType shapeType_;
        IRMath::Color color_;
    };
    std::vector<ChildSnapshot> children;
    // forEachComponent only supports a single component type;
    // getComponent<C_LocalTransform> per-entity is the cleanest option
    // available until the API gains multi-component iteration.
    IREntity::forEachComponent<IRComponents::C_ShapeDescriptor>(
        [&](IREntity::EntityId id, IRComponents::C_ShapeDescriptor &desc) {
            const auto &pos = IREntity::getComponent<IRComponents::C_LocalTransform>(id);
            children.push_back({pos.translation_, desc.shapeType_, desc.color_});
        }
    );

    ASSERT_EQ(children.size(), 3u);

    // The asset module's iteration order is insertion order; spawn preserves it.
    EXPECT_EQ(children[0].shapeType_, IRRender::ShapeType::BOX);
    EXPECT_FLOAT_EQ(children[0].offset_.x, 1.0f);
    EXPECT_EQ(children[0].color_.red_, 255);
    EXPECT_EQ(children[0].color_.green_, 0);

    EXPECT_EQ(children[1].shapeType_, IRRender::ShapeType::SPHERE);
    EXPECT_FLOAT_EQ(children[1].offset_.y, 2.0f);
    EXPECT_EQ(children[1].color_.green_, 255);

    EXPECT_EQ(children[2].shapeType_, IRRender::ShapeType::CYLINDER);
    EXPECT_FLOAT_EQ(children[2].offset_.z, 3.0f);
    EXPECT_EQ(children[2].color_.blue_, 255);
}

// The spawn error paths mark the whole spawned tree; nothing may survive the
// drain. The fixture is headless, so no detached canvas exists to reclaim.
TEST_F(PrefabApi, SetupErrorDestroysShapesAndSetupAttachedDescendants) {
    const IREntity::EntityId bystander = IREntity::createEntity();
    const IREntity::EntityId extra = IREntity::createEntity();
    const IREntity::EntityId extraChild = IREntity::createEntity();
    m_lua.lua()["g_extra"] = static_cast<lua_Integer>(extra);
    m_lua.lua()["g_extra_child"] = static_cast<lua_Integer>(extraChild);

    PrefabFiles f = writeShapesFixture(
        "setup_error_cleanup",
        std::string{"return {\n  prefab_version = 1,\n  voxel_ref = '"} + std::string{kTmpDir} +
            "/prefab_test_shapes_setup_error_cleanup.vxs',\n"
            "  setup = function(entity)\n"
            "    IREntity.setParent(g_extra, entity)\n"
            "    IREntity.setParent(g_extra_child, g_extra)\n"
            "    error('boom')\n"
            "  end,\n"
            "}\n"
    );
    IRPrefab::Prefab::registerPrefab("p", f.prefab_path_);
    auto r = IRPrefab::Prefab::spawnPrefab(m_lua, "p", vec3(0.0f));
    EXPECT_EQ(r.entity_, IREntity::kNullEntity);
    ASSERT_NE(r.error_.find("setup callback failed"), std::string::npos) << r.error_;

    // Marked, not yet drained: the root (the one C_RotationMode holder), its
    // three SHAPES children, and the setup-attached pair are all still live.
    EXPECT_EQ(IREntity::countComponents<IRComponents::C_RotationMode>(), 1);
    EXPECT_EQ(IREntity::countComponents<IRComponents::C_ShapeDescriptor>(), 3);
    ASSERT_NE(m_entity_manager.getParent(extra), IREntity::kNullEntity);
    EXPECT_EQ(m_entity_manager.getParent(extraChild), extra);

    m_entity_manager.destroyMarkedEntities();
    EXPECT_EQ(IREntity::countComponents<IRComponents::C_RotationMode>(), 0);
    EXPECT_EQ(IREntity::countComponents<IRComponents::C_ShapeDescriptor>(), 0);
    EXPECT_FALSE(IREntity::entityExists(extra));
    EXPECT_FALSE(IREntity::entityExists(extraChild));
    EXPECT_TRUE(IREntity::entityExists(bystander));
}

// Setup moves a shape out of the root's tree before failing; the spawn still
// owns it, so the cleanup must reach it and a descendant setup gave it.
TEST_F(PrefabApi, SetupErrorDestroysShapeMovedOutOfTree) {
    const IREntity::EntityId bystander = IREntity::createEntity();
    const IREntity::EntityId adopted = IREntity::createEntity();
    m_lua.lua()["g_adopted"] = static_cast<lua_Integer>(adopted);

    PrefabFiles f = writeShapesFixture(
        "setup_error_moved_shape",
        std::string{"return {\n  prefab_version = 1,\n  voxel_ref = '"} + std::string{kTmpDir} +
            "/prefab_test_shapes_setup_error_moved_shape.vxs',\n"
            "  setup = function(entity)\n"
            "    local moved = nil\n"
            "    IREntity.forEachChild(entity, function(child)\n"
            "      if moved == nil then moved = child end\n"
            "    end)\n"
            "    IREntity.clearParent(moved)\n"
            "    IREntity.setParent(g_adopted, moved)\n"
            "    error('boom')\n"
            "  end,\n"
            "}\n"
    );
    IRPrefab::Prefab::registerPrefab("p", f.prefab_path_);
    auto r = IRPrefab::Prefab::spawnPrefab(m_lua, "p", vec3(0.0f));
    EXPECT_EQ(r.entity_, IREntity::kNullEntity);
    ASSERT_NE(r.error_.find("setup callback failed"), std::string::npos) << r.error_;
    const IREntity::EntityId moved = m_entity_manager.getParent(adopted);
    ASSERT_NE(moved, IREntity::kNullEntity);
    EXPECT_EQ(m_entity_manager.getParent(moved), IREntity::kNullEntity);

    m_entity_manager.destroyMarkedEntities();
    EXPECT_EQ(IREntity::countComponents<IRComponents::C_RotationMode>(), 0);
    EXPECT_EQ(IREntity::countComponents<IRComponents::C_ShapeDescriptor>(), 0);
    EXPECT_FALSE(IREntity::entityExists(adopted));
    EXPECT_TRUE(IREntity::entityExists(bystander));
}

TEST_F(PrefabApi, ComponentsErrorDestroysRootAndShapeChildren) {
    PrefabFiles f = writeShapesFixture(
        "components_error_cleanup",
        std::string{"return {\n  prefab_version = 1,\n  voxel_ref = '"} + std::string{kTmpDir} +
            "/prefab_test_shapes_components_error_cleanup.vxs',\n"
            "  components = { C_DoesNotExist = {} },\n"
            "}\n"
    );
    IRPrefab::Prefab::registerPrefab("p", f.prefab_path_);
    auto r = IRPrefab::Prefab::spawnPrefab(m_lua, "p", vec3(0.0f));
    EXPECT_EQ(r.entity_, IREntity::kNullEntity);
    ASSERT_NE(r.error_.find("no factory registered"), std::string::npos) << r.error_;

    EXPECT_EQ(IREntity::countComponents<IRComponents::C_RotationMode>(), 1);
    EXPECT_EQ(IREntity::countComponents<IRComponents::C_ShapeDescriptor>(), 3);

    m_entity_manager.destroyMarkedEntities();
    EXPECT_EQ(IREntity::countComponents<IRComponents::C_RotationMode>(), 0);
    EXPECT_EQ(IREntity::countComponents<IRComponents::C_ShapeDescriptor>(), 0);
}

TEST_F(PrefabApi, SpawnSkipsShapesAttachmentWhenAbsent) {
    // A prefab without voxel_ref must still spawn cleanly with zero
    // shape children. Sanity check that the SHAPES path doesn't leak
    // into prefabs that opted out.
    PrefabFiles f = writeFixtureSet("no_voxel", "return { prefab_version = 1 }\n");
    IRPrefab::Prefab::registerPrefab("p", f.prefab_path_);
    auto r = IRPrefab::Prefab::spawnPrefab(m_lua, "p", vec3(0.0f));
    ASSERT_NE(r.entity_, IREntity::kNullEntity) << r.error_;

    EXPECT_EQ(IREntity::countComponents<IRComponents::C_ShapeDescriptor>(), 0);
}

// ---- bind points: attach + IREntity.bindPoint() Lua API ---------------------

TEST_F(PrefabApi, SpawnAttachesBindPointsFromRig) {
    PrefabFiles f = writeBindPointFixtureSet(
        "bind_points",
        std::string{"return { prefab_version = 1, rig_ref = '"} + std::string{kTmpDir} +
            "/prefab_test_bind_points.rig' }\n"
    );
    IRPrefab::Prefab::registerPrefab("p", f.prefab_path_);
    auto r = IRPrefab::Prefab::spawnPrefab(m_lua, "p", vec3(0.0f));
    ASSERT_NE(r.entity_, IREntity::kNullEntity) << r.error_;

    auto bpOpt = IREntity::getComponentOptional<IRComponents::C_BindPoints>(r.entity_);
    ASSERT_TRUE(bpOpt.has_value());
    const auto &bp = *bpOpt.value();
    ASSERT_EQ(bp.points_.size(), 2u);
    ASSERT_TRUE(bp.hasPoint("root"));
    ASSERT_TRUE(bp.hasPoint("tip"));
    EXPECT_EQ(bp.points_.at("tip").boneId_, 1u);
    EXPECT_FLOAT_EQ(bp.points_.at("tip").offset_.z, 1.0f);
}

TEST_F(PrefabApi, BindPointResolvesViaJointChain) {
    PrefabFiles f = writeBindPointFixtureSet(
        "bind_resolve",
        std::string{"return {\n"} +
            "  prefab_version = 1,\n"
            "  rig_ref = '" +
            std::string{kTmpDir} +
            "/prefab_test_bind_resolve.rig',\n"
            "  setup = function(entity)\n"
            "    local off, rot = IREntity.bindPoint(entity, 'tip')\n"
            "    g_off_x, g_off_y, g_off_z = off.x, off.y, off.z\n"
            "    g_rot_x, g_rot_y, g_rot_z, g_rot_w = rot.x, rot.y, rot.z, rot.w\n"
            "  end,\n"
            "}\n"
    );
    IRPrefab::Prefab::registerPrefab("p", f.prefab_path_);
    auto r = IRPrefab::Prefab::spawnPrefab(m_lua, "p", vec3(0.0f));
    ASSERT_NE(r.entity_, IREntity::kNullEntity) << r.error_;

    auto &lua = m_lua.lua();
    // Joint 0 at (1,2,3) identity; joint 1 (child of 0) local (4,5,6)
    // identity; bp "tip" on joint 1 with offset (0,0,1). World offset
    // composes to (1+4+0, 2+5+0, 3+6+1) = (5, 7, 10).
    EXPECT_FLOAT_EQ(lua["g_off_x"].get<float>(), 5.0f);
    EXPECT_FLOAT_EQ(lua["g_off_y"].get<float>(), 7.0f);
    EXPECT_FLOAT_EQ(lua["g_off_z"].get<float>(), 10.0f);
    // Identity rotation propagates unchanged.
    EXPECT_FLOAT_EQ(lua["g_rot_w"].get<float>(), 1.0f);
    EXPECT_FLOAT_EQ(lua["g_rot_x"].get<float>(), 0.0f);
}

TEST_F(PrefabApi, BindPointResolvesWithNonIdentityParentRotation) {
    // Joint 0 (root): translation (0,0,0), 90° rotation around Y axis.
    // Joint 1 (child of 0): local translation (1,0,0), identity rotation.
    // Under 90°Y, (1,0,0) → (0,0,-1), so chain translation = (0,0,-1).
    // Bind point "end" on joint 1, offset (1,0,0) → (0,0,-1) under 90°Y.
    // Expected world offset = (0,0,-1) + (0,0,-1) = (0,0,-2).
    constexpr float kS =
        0.70710678118f; // sqrt(2)/2: sin/cos of 45°, the 90°Y quaternion components

    const std::string rigName = "prefab_test_rot_parent";
    const std::string prefabPath = std::string{kTmpDir} + "/prefab_test_rot_parent.prefab.lua";

    IRAsset::Rig rig;
    rig.joints_.resize(2);
    rig.joints_[0].translation_ = vec4(0.0f, 0.0f, 0.0f, 0.0f);
    rig.joints_[0].rotation_ = vec4(0.0f, kS, 0.0f, kS); // 90° around Y: (qx=0, qy=kS, qz=0, qw=kS)
    rig.joints_[0].parentIndex_ = 0;
    rig.joints_[0].name_ = "root";
    rig.joints_[1].translation_ = vec4(1.0f, 0.0f, 0.0f, 0.0f);
    rig.joints_[1].rotation_ = vec4(0.0f, 0.0f, 0.0f, 1.0f);
    rig.joints_[1].parentIndex_ = 0;
    rig.joints_[1].name_ = "end_joint";

    rig.bindPoints_.resize(1);
    rig.bindPoints_[0].boneId_ = 1;
    rig.bindPoints_[0].offset_ = vec3(1.0f, 0.0f, 0.0f);
    rig.bindPoints_[0].name_ = "end";

    IRAsset::saveRig(rigName, kTmpDir, rig);

    {
        std::ofstream out(prefabPath);
        out << "return {\n"
               "  prefab_version = 1,\n"
               "  rig_ref = '"
            << std::string{kTmpDir} << "/" << rigName
            << ".rig',\n"
               "  setup = function(entity)\n"
               "    local off, rot = IREntity.bindPoint(entity, 'end')\n"
               "    g_off_x, g_off_y, g_off_z = off.x, off.y, off.z\n"
               "    g_rot_x, g_rot_y, g_rot_z, g_rot_w = rot.x, rot.y, rot.z, rot.w\n"
               "  end,\n"
               "}\n";
    }

    IRPrefab::Prefab::registerPrefab("p", prefabPath);
    auto r = IRPrefab::Prefab::spawnPrefab(m_lua, "p", vec3(0.0f));
    ASSERT_NE(r.entity_, IREntity::kNullEntity) << r.error_;

    auto &lua = m_lua.lua();
    constexpr float kEps = 1e-5f;
    EXPECT_NEAR(lua["g_off_x"].get<float>(), 0.0f, kEps);
    EXPECT_NEAR(lua["g_off_y"].get<float>(), 0.0f, kEps);
    EXPECT_NEAR(lua["g_off_z"].get<float>(), -2.0f, kEps);
    // World rotation = 90°Y: (qx=0, qy=kS, qz=0, qw=kS).
    EXPECT_NEAR(lua["g_rot_x"].get<float>(), 0.0f, kEps);
    EXPECT_NEAR(lua["g_rot_y"].get<float>(), kS, kEps);
    EXPECT_NEAR(lua["g_rot_z"].get<float>(), 0.0f, kEps);
    EXPECT_NEAR(lua["g_rot_w"].get<float>(), kS, kEps);
}

TEST_F(PrefabApi, BindPointOverridesApplied) {
    PrefabFiles f = writeBindPointFixtureSet(
        "bind_override",
        std::string{"return {\n"} +
            "  prefab_version = 1,\n"
            "  rig_ref = '" +
            std::string{kTmpDir} +
            "/prefab_test_bind_override.rig',\n"
            "  bind_point_overrides = {\n"
            "    tip = { offset = vec3.new(2, 2, 2) },\n"
            "  },\n"
            "  setup = function(entity)\n"
            "    local off, _ = IREntity.bindPoint(entity, 'tip')\n"
            "    g_off_x, g_off_y, g_off_z = off.x, off.y, off.z\n"
            "  end,\n"
            "}\n"
    );
    IRPrefab::Prefab::registerPrefab("p", f.prefab_path_);
    auto r = IRPrefab::Prefab::spawnPrefab(m_lua, "p", vec3(0.0f));
    ASSERT_NE(r.entity_, IREntity::kNullEntity) << r.error_;

    auto &lua = m_lua.lua();
    // Override changes bp.offset from (0,0,1) to (2,2,2). World offset
    // = chain world (5,7,9) + override (2,2,2) = (7,9,11).
    EXPECT_FLOAT_EQ(lua["g_off_x"].get<float>(), 7.0f);
    EXPECT_FLOAT_EQ(lua["g_off_y"].get<float>(), 9.0f);
    EXPECT_FLOAT_EQ(lua["g_off_z"].get<float>(), 11.0f);
}

// `kv.second.is<sol::table>()` reads TRUE for userdata, so a table-first
// guard admits a `bind_point_overrides` entry that is a `DecoyBindPointOverride`
// userdata instead of a real `{ offset = ..., rotation = ... }` table. Because
// the decoy's member names AND types happen to match what the reader looks
// up (`boneId`/`offset`/`rotation`), an inexact type guard would silently
// accept an override from a value that was never a table.
// `vec4`-into-`vec3FromLua` test for the same "wrong type, same field names"
// shape.
TEST_F(PrefabApi, BindPointOverridesIgnoresUserdataEntry) {
    m_lua.lua().new_usertype<DecoyBindPointOverride>(
        "DecoyBindPointOverride",
        sol::constructors<DecoyBindPointOverride()>(),
        "boneId",
        &DecoyBindPointOverride::boneId_,
        "offset",
        &DecoyBindPointOverride::offset_,
        "rotation",
        &DecoyBindPointOverride::rotation_
    );

    PrefabFiles f = writeBindPointFixtureSet(
        "bind_override_userdata",
        std::string{"return {\n"} +
            "  prefab_version = 1,\n"
            "  rig_ref = '" +
            std::string{kTmpDir} +
            "/prefab_test_bind_override_userdata.rig',\n"
            "  bind_point_overrides = {\n"
            "    tip = DecoyBindPointOverride.new(),\n"
            "  },\n"
            "  setup = function(entity)\n"
            "    local off, _ = IREntity.bindPoint(entity, 'tip')\n"
            "    g_off_x, g_off_y, g_off_z = off.x, off.y, off.z\n"
            "  end,\n"
            "}\n"
    );
    IRPrefab::Prefab::registerPrefab("p", f.prefab_path_);
    IRPrefab::Prefab::SpawnResult r;
    ASSERT_NO_THROW(r = IRPrefab::Prefab::spawnPrefab(m_lua, "p", vec3(0.0f)));
    ASSERT_NE(r.entity_, IREntity::kNullEntity) << r.error_;

    auto &lua = m_lua.lua();
    // The userdata entry is skipped entirely (guard's `continue`), so the
    // bind point keeps its rig-authored offset (0,0,1): world offset =
    // chain world (5,7,9) + rig offset (0,0,1) = (5,7,10).
    EXPECT_FLOAT_EQ(lua["g_off_x"].get<float>(), 5.0f);
    EXPECT_FLOAT_EQ(lua["g_off_y"].get<float>(), 7.0f);
    EXPECT_FLOAT_EQ(lua["g_off_z"].get<float>(), 10.0f);
}

TEST_F(PrefabApi, BindPointMissingReturnsNil) {
    PrefabFiles f = writeBindPointFixtureSet(
        "bind_missing",
        std::string{"return {\n"} +
            "  prefab_version = 1,\n"
            "  rig_ref = '" +
            std::string{kTmpDir} +
            "/prefab_test_bind_missing.rig',\n"
            "  setup = function(entity)\n"
            "    local off, rot = IREntity.bindPoint(entity, 'nope')\n"
            "    g_off_is_nil = (off == nil)\n"
            "    g_rot_is_nil = (rot == nil)\n"
            "  end,\n"
            "}\n"
    );
    IRPrefab::Prefab::registerPrefab("p", f.prefab_path_);
    auto r = IRPrefab::Prefab::spawnPrefab(m_lua, "p", vec3(0.0f));
    ASSERT_NE(r.entity_, IREntity::kNullEntity) << r.error_;

    auto &lua = m_lua.lua();
    EXPECT_TRUE(lua["g_off_is_nil"].get<bool>());
    EXPECT_TRUE(lua["g_rot_is_nil"].get<bool>());
}

// ---- voxel_ref DENSE / HYBRID attachment ----------------------------------

// Build a small DENSE `.vxs` (2×2×2 = 8 voxels) at a non-zero origin so
// the round-trip exercises both bounds and per-voxel record carry-over.
// Returns the fixture set so individual tests can address subsets.
PrefabFiles writeDenseFixture(const std::string &tag, const std::string &prefabBody) {
    PrefabFiles f;
    f.voxel_path_ = std::string{kTmpDir} + "/prefab_test_dense_" + tag + ".vxs";
    f.rig_dir_ = kTmpDir;
    f.rig_name_ = "prefab_test_dense_" + tag;
    f.prefab_path_ = std::string{kTmpDir} + "/prefab_test_dense_" + tag + ".prefab.lua";

    IRAsset::DenseVoxelSet dense;
    dense.boundsMin_ = IRMath::ivec3(1, 2, 3);
    dense.boundsMax_ = IRMath::ivec3(3, 4, 5); // 2x2x2 = 8 voxels
    dense.voxels_.resize(8);
    for (std::size_t i = 0; i < dense.voxels_.size(); ++i) {
        // Per-voxel signature so a round-trip mismatch surfaces in a test
        // assertion rather than a silent value drift.
        dense.voxels_[i].color_ = IRMath::Color{static_cast<std::uint8_t>(10 + i), 0, 0, 255};
        dense.voxels_[i].material_id_ = static_cast<std::uint8_t>(i);
        dense.voxels_[i].bone_id_ = static_cast<std::uint8_t>(i * 2);
    }
    IRAsset::saveDenseVoxelSet(f.voxel_path_, dense);

    std::ofstream out(f.prefab_path_);
    out << prefabBody;
    return f;
}

// Same shape as `writeDenseFixture` but emits a HYBRID `.vxs` — a small
// SHAPES half (one BOX) plus the DENSE half — to confirm both attach
// on the same root entity from a single voxel_ref.
PrefabFiles writeHybridFixture(const std::string &tag, const std::string &prefabBody) {
    PrefabFiles f;
    f.voxel_path_ = std::string{kTmpDir} + "/prefab_test_hybrid_" + tag + ".vxs";
    f.rig_dir_ = kTmpDir;
    f.rig_name_ = "prefab_test_hybrid_" + tag;
    f.prefab_path_ = std::string{kTmpDir} + "/prefab_test_hybrid_" + tag + ".prefab.lua";

    std::vector<IRAsset::ShapeRecord> shapes(1);
    shapes[0].shapeTypeId_ = static_cast<std::uint32_t>(IRRender::ShapeType::BOX);
    shapes[0].params_ = vec4(1.0f, 1.0f, 1.0f, 0.0f);
    shapes[0].color_ = IRMath::Color{200, 100, 50, 255};
    shapes[0].offset_ = IRMath::vec3(5.0f, 0.0f, 0.0f);

    IRAsset::DenseVoxelSet dense;
    dense.boundsMin_ = IRMath::ivec3(0);
    dense.boundsMax_ = IRMath::ivec3(2, 2, 1); // 2x2x1 = 4 voxels
    dense.voxels_.resize(4);
    for (std::size_t i = 0; i < dense.voxels_.size(); ++i) {
        dense.voxels_[i].color_ = IRMath::Color{0, static_cast<std::uint8_t>(30 + i), 0, 255};
    }
    IRAsset::saveVoxelSet(f.voxel_path_, shapes, dense);

    std::ofstream out(f.prefab_path_);
    out << prefabBody;
    return f;
}

TEST_F(PrefabApi, SpawnAttachesDenseVoxelSetHeadless) {
    PrefabFiles f = writeDenseFixture(
        "attach",
        std::string{"return { prefab_version = 1, voxel_ref = '"} + std::string{kTmpDir} +
            "/prefab_test_dense_attach.vxs' }\n"
    );
    IRPrefab::Prefab::registerPrefab("p", f.prefab_path_);
    auto r = IRPrefab::Prefab::spawnPrefab(m_lua, "p", vec3(0.0f));
    ASSERT_NE(r.entity_, IREntity::kNullEntity) << r.error_;

    // Record count matches `dense.voxelCount`. The test runs headless (no
    // canvas), so the data lives in
    // `pendingVoxels()` and `numVoxels_` is 0 — `recordCount()` unifies
    // the two paths.
    const auto &voxelSet = IREntity::getComponent<IRComponents::C_VoxelSetNew>(r.entity_);
    EXPECT_EQ(voxelSet.recordCount(), 8u);
    EXPECT_EQ(voxelSet.numVoxels_, 0); // headless → staged, not pool-allocated
    EXPECT_EQ(voxelSet.canvasEntity_, IREntity::kNullEntity);
    EXPECT_EQ(voxelSet.pendingBoundsMin().x, 1);
    EXPECT_EQ(voxelSet.pendingBoundsMin().y, 2);
    EXPECT_EQ(voxelSet.pendingBoundsMin().z, 3);

    // The bounds → size derivation must agree with `voxelCount()`.
    ASSERT_EQ(voxelSet.pendingVoxels().size(), 8u);
    // Spot-check a couple of records — the per-voxel signature emitted by
    // the fixture carries through unmodified.
    EXPECT_EQ(voxelSet.pendingVoxels()[0].color_.red_, 10);
    EXPECT_EQ(voxelSet.pendingVoxels()[7].color_.red_, 17);
    EXPECT_EQ(voxelSet.pendingVoxels()[3].material_id_, 3);
    EXPECT_EQ(voxelSet.pendingVoxels()[3].bone_id_, 6);
}

TEST_F(PrefabApi, SpawnAttachesHybridShapesAndDenseOnSameEntity) {
    PrefabFiles f = writeHybridFixture(
        "attach",
        std::string{"return { prefab_version = 1, voxel_ref = '"} + std::string{kTmpDir} +
            "/prefab_test_hybrid_attach.vxs' }\n"
    );
    IRPrefab::Prefab::registerPrefab("p", f.prefab_path_);
    auto r = IRPrefab::Prefab::spawnPrefab(m_lua, "p", vec3(0.0f));
    ASSERT_NE(r.entity_, IREntity::kNullEntity) << r.error_;

    // SHAPES half — one BOX child entity attached under the root.
    EXPECT_EQ(IREntity::countComponents<IRComponents::C_ShapeDescriptor>(), 1);

    // DENSE half — C_VoxelSetNew on the same root entity, record count
    // equals the dense voxel volume.
    const auto &voxelSet = IREntity::getComponent<IRComponents::C_VoxelSetNew>(r.entity_);
    EXPECT_EQ(voxelSet.recordCount(), 4u);
    EXPECT_EQ(voxelSet.pendingVoxels().size(), 4u);
    EXPECT_EQ(voxelSet.pendingVoxels()[1].color_.green_, 31);
}

// ---- declarative components table ----------------------------------

TEST_F(PrefabApi, ComponentsTableAttachesAndAppliesOverride) {
    // Binding registers the factory as a side effect; mirrors the wiring
    // a creation does via `registerTypesFromTraits<C_ZoomLevel>()`.
    IRScript::bindLuaType<IRComponents::C_ZoomLevel>(m_lua);

    PrefabFiles f = writeFixtureSet(
        "components_zoom",
        "return {\n"
        "  prefab_version = 1,\n"
        "  components = { C_ZoomLevel = { zoom = 5.0 } },\n"
        "}\n"
    );
    IRPrefab::Prefab::registerPrefab("p", f.prefab_path_);
    auto r = IRPrefab::Prefab::spawnPrefab(m_lua, "p", vec3(0.0f));
    ASSERT_NE(r.entity_, IREntity::kNullEntity) << r.error_;

    const auto &z = IREntity::getComponent<IRComponents::C_ZoomLevel>(r.entity_);
    EXPECT_FLOAT_EQ(z.zoom_.x, 5.0f);
    EXPECT_FLOAT_EQ(z.zoom_.y, 5.0f);
}

TEST_F(PrefabApi, ComponentsTableEmptyOverrideUsesDefaults) {
    // Empty override table → component constructed with its default ctor.
    IRScript::bindLuaType<IRComponents::C_ZoomLevel>(m_lua);

    PrefabFiles f = writeFixtureSet(
        "components_defaults",
        "return {\n"
        "  prefab_version = 1,\n"
        "  components = { C_ZoomLevel = {} },\n"
        "}\n"
    );
    IRPrefab::Prefab::registerPrefab("p", f.prefab_path_);
    auto r = IRPrefab::Prefab::spawnPrefab(m_lua, "p", vec3(0.0f));
    ASSERT_NE(r.entity_, IREntity::kNullEntity) << r.error_;

    const IRComponents::C_ZoomLevel defaults{};
    const auto &z = IREntity::getComponent<IRComponents::C_ZoomLevel>(r.entity_);
    EXPECT_FLOAT_EQ(z.zoom_.x, defaults.zoom_.x);
    EXPECT_FLOAT_EQ(z.zoom_.y, defaults.zoom_.y);
}

TEST_F(PrefabApi, ComponentsTableUnknownComponentErrors) {
    // No factory registered for `C_DoesNotExist`. Spawn fails with a
    // message naming the missing factory and surfacing the binding-fix
    // hint; the entity is destroyed so the registry is not left dirty.
    PrefabFiles f = writeFixtureSet(
        "components_unknown",
        "return {\n"
        "  prefab_version = 1,\n"
        "  components = { C_DoesNotExist = {} },\n"
        "}\n"
    );
    IRPrefab::Prefab::registerPrefab("p", f.prefab_path_);
    auto r = IRPrefab::Prefab::spawnPrefab(m_lua, "p", vec3(0.0f));
    EXPECT_EQ(r.entity_, IREntity::kNullEntity);
    EXPECT_NE(r.error_.find("no factory registered"), std::string::npos) << r.error_;
    EXPECT_NE(r.error_.find("C_DoesNotExist"), std::string::npos) << r.error_;
}

TEST_F(PrefabApi, ComponentsTableNonTableEntryErrors) {
    // A non-table value (`components = { C_ZoomLevel = 42 }`) is a
    // schema error — catches the typo class instead of silently no-op'ing.
    IRScript::bindLuaType<IRComponents::C_ZoomLevel>(m_lua);

    PrefabFiles f = writeFixtureSet(
        "components_non_table",
        "return {\n"
        "  prefab_version = 1,\n"
        "  components = { C_ZoomLevel = 42 },\n"
        "}\n"
    );
    IRPrefab::Prefab::registerPrefab("p", f.prefab_path_);
    auto r = IRPrefab::Prefab::spawnPrefab(m_lua, "p", vec3(0.0f));
    EXPECT_EQ(r.entity_, IREntity::kNullEntity);
    EXPECT_NE(r.error_.find("must be a table"), std::string::npos) << r.error_;
}

// `kv.second.is<sol::table>()` reads TRUE for userdata, so a table-first
// guard admits a `components['C_ZoomLevel']` override that is a vec3
// userdata instead of a real field-overrides table. Unlike the plain-42
// case (`ComponentsTableNonTableEntryErrors`, not userdata), an inexact
// type guard would hand the userdata to a factory that indexes `zoom`.
// ASSERT_NO_THROW makes that type confusion a test failure.
TEST_F(PrefabApi, ComponentsTableUserdataEntryErrors) {
    IRScript::bindLuaType<IRComponents::C_ZoomLevel>(m_lua);

    PrefabFiles f = writeFixtureSet(
        "components_userdata",
        "return {\n"
        "  prefab_version = 1,\n"
        "  components = { C_ZoomLevel = vec3.new(1, 2, 3) },\n"
        "}\n"
    );
    IRPrefab::Prefab::registerPrefab("p", f.prefab_path_);
    IRPrefab::Prefab::SpawnResult r;
    ASSERT_NO_THROW(r = IRPrefab::Prefab::spawnPrefab(m_lua, "p", vec3(0.0f)));
    EXPECT_EQ(r.entity_, IREntity::kNullEntity);
    EXPECT_NE(r.error_.find("must be a table"), std::string::npos) << r.error_;
}

TEST_F(PrefabApi, ComponentsRunBeforeSetupCallback) {
    // Verify components attach before setup runs: final zoom is 7.5f and
    // setup callback executed ('ran' flag set).
    IRScript::bindLuaType<IRComponents::C_ZoomLevel>(m_lua);

    PrefabFiles f = writeFixtureSet(
        "components_before_setup",
        "g_zoom = nil\n"
        "return {\n"
        "  prefab_version = 1,\n"
        "  components = { C_ZoomLevel = { zoom = 7.5 } },\n"
        "  setup = function(entity)\n"
        "    g_zoom = 'ran'\n"
        "  end,\n"
        "}\n"
    );
    IRPrefab::Prefab::registerPrefab("p", f.prefab_path_);
    auto r = IRPrefab::Prefab::spawnPrefab(m_lua, "p", vec3(0.0f));
    ASSERT_NE(r.entity_, IREntity::kNullEntity) << r.error_;

    const auto &z = IREntity::getComponent<IRComponents::C_ZoomLevel>(r.entity_);
    EXPECT_FLOAT_EQ(z.zoom_.x, 7.5f);
    EXPECT_EQ(m_lua.lua()["g_zoom"].get<std::string>(), "ran");
}

TEST_F(PrefabApi, SpawnsAutoSpinFromManifest) {
    IRScript::bindLuaType<IRComponents::C_AutoSpin>(m_lua);

    PrefabFiles f = writeFixtureSet(
        "components_auto_spin",
        "return {\n"
        "  prefab_version = 1,\n"
        "  components = { C_AutoSpin = { axis = { 0, 1, 0 }, radiansPerFrame = 0.02 } },\n"
        "}\n"
    );
    IRPrefab::Prefab::registerPrefab("p", f.prefab_path_);
    auto r = IRPrefab::Prefab::spawnPrefab(m_lua, "p", vec3(0.0f));
    ASSERT_NE(r.entity_, IREntity::kNullEntity) << r.error_;

    const auto &spin = IREntity::getComponent<IRComponents::C_AutoSpin>(r.entity_);
    EXPECT_EQ(spin.axis_, vec3(0.0f, 1.0f, 0.0f));
    EXPECT_FLOAT_EQ(spin.radiansPerFrame_, 0.02f);
}

TEST_F(PrefabApi, SpawnsAStaticResidentFromManifest) {
    IRScript::bindLuaType<IRComponents::C_Static>(m_lua);

    PrefabFiles f = writeFixtureSet(
        "components_static",
        "return {\n"
        "  prefab_version = 1,\n"
        "  components = { C_Static = {} },\n"
        "}\n"
    );
    IRPrefab::Prefab::registerPrefab("p", f.prefab_path_);
    auto r = IRPrefab::Prefab::spawnPrefab(m_lua, "p", vec3(0.0f));
    ASSERT_NE(r.entity_, IREntity::kNullEntity) << r.error_;
    EXPECT_TRUE(IRPrefab::Static::isStatic(r.entity_));
    EXPECT_FALSE(IRPrefab::Static::isSettled(r.entity_));
}

TEST_F(PrefabApi, AutoSpinManifestOmittedFieldsKeepDefaults) {
    IRScript::bindLuaType<IRComponents::C_AutoSpin>(m_lua);

    PrefabFiles f = writeFixtureSet(
        "components_auto_spin_defaults",
        "return {\n"
        "  prefab_version = 1,\n"
        "  components = { C_AutoSpin = { radiansPerFrame = 0.5 } },\n"
        "}\n"
    );
    IRPrefab::Prefab::registerPrefab("p", f.prefab_path_);
    auto r = IRPrefab::Prefab::spawnPrefab(m_lua, "p", vec3(0.0f));
    ASSERT_NE(r.entity_, IREntity::kNullEntity) << r.error_;

    const auto &spin = IREntity::getComponent<IRComponents::C_AutoSpin>(r.entity_);
    EXPECT_EQ(spin.axis_, IRComponents::C_AutoSpin{}.axis_);
    EXPECT_FLOAT_EQ(spin.radiansPerFrame_, 0.5f);
}

// ---- additivity: unknown top-level keys do not break the load -------------

// ---- Lua-registered components in manifests -------------------------

TEST_F(PrefabApi, SpawnsLuaRegisteredComponentFromManifest) {
    m_lua.lua().safe_script(
        "SpawnedTag = IRComponent.register('SpawnedTag', {\n"
        "  count = 1,\n"
        "  offset = { type = 'vec3' },\n"
        "})\n"
    );
    PrefabFiles f = writeFixtureSet(
        "components_lua_typed",
        "return {\n"
        "  prefab_version = 1,\n"
        "  components = { SpawnedTag = { count = 7, offset = { x = 1, y = -2, z = 3.5 } } },\n"
        "}\n"
    );
    IRPrefab::Prefab::registerPrefab("p", f.prefab_path_);
    auto r = IRPrefab::Prefab::spawnPrefab(m_lua, "p", vec3(0.0f));
    ASSERT_NE(r.entity_, IREntity::kNullEntity) << r.error_;

    m_lua.lua()["spawned"] = IRScript::LuaEntity{r.entity_};
    const sol::table row =
        m_lua.lua().safe_script("return IREntity.getLuaComponent(spawned, SpawnedTag)");
    EXPECT_EQ(row.get<int>("count"), 7);
    const sol::table offset = row["offset"];
    EXPECT_FLOAT_EQ(offset.get<float>("x"), 1.0f);
    EXPECT_FLOAT_EQ(offset.get<float>("y"), -2.0f);
    EXPECT_FLOAT_EQ(offset.get<float>("z"), 3.5f);
}

TEST_F(PrefabApi, LuaRegisteredComponentRejectsUnknownField) {
    m_lua.lua().safe_script("IRComponent.register('StrictTag', { count = 1 })");
    PrefabFiles f = writeFixtureSet(
        "components_lua_typed_unknown",
        "return {\n"
        "  prefab_version = 1,\n"
        "  components = { StrictTag = { cuont = 7 } },\n"
        "}\n"
    );
    IRPrefab::Prefab::registerPrefab("p", f.prefab_path_);
    auto r = IRPrefab::Prefab::spawnPrefab(m_lua, "p", vec3(0.0f));
    EXPECT_EQ(r.entity_, IREntity::kNullEntity);
    EXPECT_NE(r.error_.find("has no field 'cuont'"), std::string::npos) << r.error_;
}

TEST_F(PrefabApi, LuaRegisteredComponentRejectsWrongFieldType) {
    m_lua.lua().safe_script("IRComponent.register('TypedTag', { count = 1 })");
    PrefabFiles f = writeFixtureSet(
        "components_lua_typed_wrong_type",
        "return {\n"
        "  prefab_version = 1,\n"
        "  components = { TypedTag = { count = 2.5 } },\n"
        "}\n"
    );
    IRPrefab::Prefab::registerPrefab("p", f.prefab_path_);
    auto r = IRPrefab::Prefab::spawnPrefab(m_lua, "p", vec3(0.0f));
    EXPECT_EQ(r.entity_, IREntity::kNullEntity);
    EXPECT_NE(r.error_.find("expects a int32 value"), std::string::npos) << r.error_;
}

TEST_F(PrefabApi, ListsComponentFactories) {
    IRScript::bindLuaType<IRComponents::C_ZoomLevel>(m_lua);
    m_lua.lua().safe_script("IRComponent.register('ListedTag', { count = 1 })");

    const std::vector<std::string> names = IRPrefab::Prefab::listComponentFactories();
    EXPECT_NE(std::find(names.begin(), names.end(), "C_ZoomLevel"), names.end());
    EXPECT_NE(std::find(names.begin(), names.end(), "ListedTag"), names.end());
    EXPECT_TRUE(std::is_sorted(names.begin(), names.end()));
}

TEST(PrefabComponentFactory, LuaScriptUnregistersItsFactoriesOnDestruction) {
    IRPrefab::Prefab::clearComponentFactories();
    {
        // Declared first so it outlives the entity manager, whose Lua-typed
        // component data holds references into the script's state.
        IRScript::LuaScript script;
        IREntity::EntityManager entityManager;
        script.bindLuaDrivenEcs();
        script.lua().safe_script("IRComponent.register('ScopedTag', { count = 1 })");
        EXPECT_NE(IRPrefab::Prefab::findComponentFactory("ScopedTag"), nullptr);
    }
    EXPECT_EQ(IRPrefab::Prefab::findComponentFactory("ScopedTag"), nullptr);
}

TEST_F(PrefabApi, UnknownTopLevelFieldsIgnored) {
    PrefabFiles f = writeFixtureSet(
        "additive",
        "return { prefab_version = 1, future_feature = { a = 1 }, another = 'x' }\n"
    );
    IRPrefab::Prefab::registerPrefab("p", f.prefab_path_);
    auto r = IRPrefab::Prefab::spawnPrefab(m_lua, "p", vec3(0.0f));
    EXPECT_NE(r.entity_, IREntity::kNullEntity) << r.error_;
}

// ---- rotation_mode + unbounded ---------------------------------------------

TEST_F(PrefabApi, SpawnDefaultsToGridRotationMode) {
    PrefabFiles f = writeFixtureSet("rot_default", "return { prefab_version = 1 }\n");
    IRPrefab::Prefab::registerPrefab("p", f.prefab_path_);
    auto r = IRPrefab::Prefab::spawnPrefab(m_lua, "p", vec3(0.0f));
    ASSERT_NE(r.entity_, IREntity::kNullEntity) << r.error_;

    auto modeOpt = IREntity::getComponentOptional<IRComponents::C_RotationMode>(r.entity_);
    ASSERT_TRUE(modeOpt.has_value());
    EXPECT_EQ(modeOpt.value()->mode_, IRComponents::RotationMode::GRID);
    // unbounded_ defaults to false on the auto-attached C_LocalTransform.
    const auto &lt = IREntity::getComponent<IRComponents::C_LocalTransform>(r.entity_);
    EXPECT_FALSE(lt.unbounded_);
    // GRID does not attach C_EntityCanvas.
    auto canvasOpt = IREntity::getComponentOptional<IRComponents::C_EntityCanvas>(r.entity_);
    EXPECT_FALSE(canvasOpt.has_value());
}

TEST_F(PrefabApi, SpawnRotationModeGridExplicit) {
    PrefabFiles f = writeFixtureSet(
        "rot_grid",
        "return { prefab_version = 1, rotation_mode = IRComponent.RotationMode.GRID }\n"
    );
    IRPrefab::Prefab::registerPrefab("p", f.prefab_path_);
    auto r = IRPrefab::Prefab::spawnPrefab(m_lua, "p", vec3(0.0f));
    ASSERT_NE(r.entity_, IREntity::kNullEntity) << r.error_;

    auto modeOpt = IREntity::getComponentOptional<IRComponents::C_RotationMode>(r.entity_);
    ASSERT_TRUE(modeOpt.has_value());
    EXPECT_EQ(modeOpt.value()->mode_, IRComponents::RotationMode::GRID);
}

TEST_F(PrefabApi, SpawnRotationModeDetachedAttachesComponent) {
    // No active RenderManager in the test fixture, so spawn skips the
    // GPU-backed canvas allocation (logged as a warning) but still tags
    // the entity DETACHED for archetype-filtered systems to see. The
    // runtime mode-change helper (`IRPrefab::RotationMode::setMode`)
    // picks the canvas up once a RenderManager exists.
    PrefabFiles f = writeFixtureSet(
        "rot_detached",
        "return { prefab_version = 1, rotation_mode = IRComponent.RotationMode.DETACHED, "
        "canvas_size = { x = 64, y = 64 } }\n"
    );
    IRPrefab::Prefab::registerPrefab("p", f.prefab_path_);
    auto r = IRPrefab::Prefab::spawnPrefab(m_lua, "p", vec3(0.0f));
    ASSERT_NE(r.entity_, IREntity::kNullEntity) << r.error_;

    auto modeOpt = IREntity::getComponentOptional<IRComponents::C_RotationMode>(r.entity_);
    ASSERT_TRUE(modeOpt.has_value());
    EXPECT_EQ(modeOpt.value()->mode_, IRComponents::RotationMode::DETACHED);
}

TEST_F(PrefabApi, SpawnUnboundedSetsLocalTransformFlag) {
    PrefabFiles f = writeFixtureSet(
        "rot_unbounded",
        "return { prefab_version = 1, rotation_mode = IRComponent.RotationMode.DETACHED, "
        "unbounded = true, canvas_size = { x = 16, y = 16 } }\n"
    );
    IRPrefab::Prefab::registerPrefab("p", f.prefab_path_);
    auto r = IRPrefab::Prefab::spawnPrefab(m_lua, "p", vec3(0.0f));
    ASSERT_NE(r.entity_, IREntity::kNullEntity) << r.error_;

    const auto &lt = IREntity::getComponent<IRComponents::C_LocalTransform>(r.entity_);
    EXPECT_TRUE(lt.unbounded_);
}

TEST_F(PrefabApi, SpawnRejectsOutOfRangeRotationMode) {
    PrefabFiles f =
        writeFixtureSet("rot_bogus", "return { prefab_version = 1, rotation_mode = 42 }\n");
    IRPrefab::Prefab::registerPrefab("p", f.prefab_path_);
    auto r = IRPrefab::Prefab::spawnPrefab(m_lua, "p", vec3(0.0f));
    EXPECT_EQ(r.entity_, IREntity::kNullEntity);
    EXPECT_NE(r.error_.find("42"), std::string::npos) << r.error_;
}

TEST_F(PrefabApi, SpawnRejectsFractionalRotationMode) {
    PrefabFiles f =
        writeFixtureSet("rot_fraction", "return { prefab_version = 1, rotation_mode = 0.5 }\n");
    IRPrefab::Prefab::registerPrefab("p", f.prefab_path_);
    auto r = IRPrefab::Prefab::spawnPrefab(m_lua, "p", vec3(0.0f));
    EXPECT_EQ(r.entity_, IREntity::kNullEntity);
    EXPECT_NE(r.error_.find("rotation_mode must be"), std::string::npos) << r.error_;
    EXPECT_EQ(r.error_.find("canvas_size"), std::string::npos) << r.error_;
}

TEST_F(PrefabApi, SpawnRejectsStringRotationMode) {
    // The schema accepts the IRComponent.RotationMode.{GRID,DETACHED} enum
    // value only — string-name lookups are deliberately rejected.
    PrefabFiles f = writeFixtureSet(
        "rot_string",
        "return { prefab_version = 1, rotation_mode = 'DETACHED' }\n"
    );
    IRPrefab::Prefab::registerPrefab("p", f.prefab_path_);
    auto r = IRPrefab::Prefab::spawnPrefab(m_lua, "p", vec3(0.0f));
    EXPECT_EQ(r.entity_, IREntity::kNullEntity);
    EXPECT_NE(r.error_.find("string"), std::string::npos) << r.error_;
}

TEST_F(PrefabApi, SpawnDetachedRequiresCanvasSize) {
    PrefabFiles f = writeFixtureSet(
        "rot_no_canvas_size",
        "return { prefab_version = 1, rotation_mode = IRComponent.RotationMode.DETACHED }\n"
    );
    IRPrefab::Prefab::registerPrefab("p", f.prefab_path_);
    auto r = IRPrefab::Prefab::spawnPrefab(m_lua, "p", vec3(0.0f));
    EXPECT_EQ(r.entity_, IREntity::kNullEntity);
    EXPECT_NE(r.error_.find("canvas_size"), std::string::npos) << r.error_;
}

TEST_F(PrefabApi, SpawnRejectsNonPositiveCanvasSize) {
    PrefabFiles f = writeFixtureSet(
        "rot_zero_canvas_size",
        "return { prefab_version = 1, rotation_mode = IRComponent.RotationMode.DETACHED, "
        "canvas_size = { x = 0, y = 32 } }\n"
    );
    IRPrefab::Prefab::registerPrefab("p", f.prefab_path_);
    auto r = IRPrefab::Prefab::spawnPrefab(m_lua, "p", vec3(0.0f));
    EXPECT_EQ(r.entity_, IREntity::kNullEntity);
    EXPECT_NE(r.error_.find("positive"), std::string::npos) << r.error_;
}

TEST_F(PrefabApi, SetRotationModeBindingDefersStructuralChange) {
    const IREntity::EntityId entity = IREntity::createEntity(
        IRComponents::C_RotationMode{IRComponents::RotationMode::DETACHED},
        IRComponents::C_EntityCanvas{}
    );
    m_lua.lua()["mode_switch_entity"] = IRScript::LuaEntity{entity};

    auto result = m_lua.lua().safe_script(
        "IRPrefab.setRotationMode(mode_switch_entity, IRComponent.RotationMode.GRID)"
    );
    ASSERT_TRUE(result.valid());
    EXPECT_TRUE(IREntity::getComponentOptional<IRComponents::C_EntityCanvas>(entity).has_value());

    IREntity::flushStructuralChanges();

    EXPECT_FALSE(IREntity::getComponentOptional<IRComponents::C_EntityCanvas>(entity).has_value());
    EXPECT_EQ(
        IREntity::getComponent<IRComponents::C_RotationMode>(entity).mode_,
        IRComponents::RotationMode::GRID
    );
}

TEST_F(PrefabApi, SetRotationModeRejectsStringMode) {
    const IREntity::EntityId entity = IREntity::createEntity();

    expectSetRotationModeRejected(
        entity,
        "IRPrefab.setRotationMode(mode_switch_entity, 'DETACHED')"
    );
}

TEST_F(PrefabApi, SetRotationModeRejectsOutOfRangeMode) {
    const IREntity::EntityId entity = IREntity::createEntity();

    expectSetRotationModeRejected(entity, "IRPrefab.setRotationMode(mode_switch_entity, 42)");
}

TEST_F(PrefabApi, SetRotationModeRejectsFractionalModeBeforeDetachedValidation) {
    const IREntity::EntityId entity = IREntity::createEntity();
    m_lua.lua()["mode_switch_entity"] = IRScript::LuaEntity{entity};

    auto result = m_lua.lua().safe_script(
        "IRPrefab.setRotationMode(mode_switch_entity, 0.5)",
        sol::script_pass_on_error
    );

    ASSERT_FALSE(result.valid());
    const std::string error = sol::error{result}.what();
    EXPECT_NE(error.find("mode must be an IRComponent.RotationMode value"), std::string::npos)
        << error;
    EXPECT_EQ(error.find("detached modes require"), std::string::npos) << error;
}

TEST_F(PrefabApi, SetRotationModeRejectsInvalidCanvasSize) {
    const IREntity::EntityId entity = IREntity::createEntity();

    expectSetRotationModeRejected(
        entity,
        "IRPrefab.setRotationMode(mode_switch_entity, IRComponent.RotationMode.DETACHED, "
        "{ canvas_size = { x = 0, y = 32 } })"
    );
}

TEST_F(PrefabApi, SetRotationModeRejectsEntityWithoutVoxelSet) {
    const IREntity::EntityId entity = IREntity::createEntity();

    expectSetRotationModeRejected(
        entity,
        "IRPrefab.setRotationMode(mode_switch_entity, IRComponent.RotationMode.DETACHED)"
    );
}

TEST_F(PrefabApi, SetRotationModeRejectsEmptyVoxelSet) {
    const IREntity::EntityId entity = IREntity::createEntity(IRComponents::C_VoxelSetNew{});

    expectSetRotationModeRejected(
        entity,
        "IRPrefab.setRotationMode(mode_switch_entity, IRComponent.RotationMode.DETACHED)"
    );
}

TEST_F(PrefabWriter, RoundTripsThroughReader) {
    const std::string voxelPath = "/tmp/prefab_writer_roundtrip_part.vxs";
    IRAsset::DenseVoxelSet dense;
    dense.boundsMin_ = IRMath::ivec3(0);
    dense.boundsMax_ = IRMath::ivec3(1);
    dense.voxels_.resize(1);
    ASSERT_TRUE(IRAsset::saveDenseVoxelSet(voxelPath, dense).ok());

    IRPrefab::Prefab::PrefabDescription written;
    IRPrefab::Prefab::PrefabPartDescription voxel;
    voxel.id_ = "body";
    voxel.voxelRef_ = voxelPath;
    voxel.transform_ = IRComponents::C_LocalTransform{
        vec3(1.25f, -2.5f, 3.75f),
        vec4(0.0f, 0.0f, 0.70710677f, 0.70710677f),
        vec3(1.0f, 2.0f, 1.0f)
    };
    voxel.rotationMode_ = IRComponents::RotationMode::DETACHED;
    voxel.canvasSize_ = IRMath::ivec2(32, 48);
    voxel.lodMax_ = IRRender::LodLevel::LOD_1;
    voxel.lodMin_ = IRRender::LodLevel::LOD_3;
    voxel.resident_ = true;
    written.parts_.push_back(voxel);

    IRPrefab::Prefab::PrefabPartDescription shape;
    shape.id_ = "marker";
    shape.shape_ = IRPrefab::Prefab::PrefabShapeDescription{
        IRMath::SDF::ShapeType::SPHERE,
        vec4(2.0f, 0.0f, 0.0f, 0.0f),
        IRMath::Color{10, 20, 30, 255},
        IRMath::SDF::SHAPE_FLAG_VISIBLE
    };
    shape.transform_.translation_ = vec3(-4.0f, 5.0f, 6.0f);
    shape.rotationMode_ = IRComponents::RotationMode::DETACHED_REVOXELIZE;
    shape.canvasSize_ = IRMath::ivec2(64, 80);
    written.parts_.push_back(shape);

    const std::string path = "/tmp/prefab_writer_roundtrip.prefab.lua";
    const std::optional<std::string> writeError = IRPrefab::Prefab::writeManifest(path, written);
    ASSERT_FALSE(writeError.has_value()) << writeError.value_or("");

    const IRPrefab::Prefab::ManifestResult read = IRPrefab::Prefab::readManifest(m_lua, path);
    ASSERT_TRUE(read.ok()) << read.error_;
    ASSERT_EQ(read.description_->parts_.size(), 2u);
    const auto &readVoxel = read.description_->parts_[0];
    EXPECT_EQ(readVoxel.id_, voxel.id_);
    EXPECT_EQ(readVoxel.voxelRef_, voxel.voxelRef_);
    EXPECT_EQ(readVoxel.transform_.translation_, voxel.transform_.translation_);
    EXPECT_EQ(readVoxel.transform_.rotation_, voxel.transform_.rotation_);
    EXPECT_EQ(readVoxel.transform_.scale_, voxel.transform_.scale_);
    EXPECT_EQ(readVoxel.rotationMode_, voxel.rotationMode_);
    EXPECT_EQ(readVoxel.canvasSize_, voxel.canvasSize_);
    EXPECT_EQ(readVoxel.lodMax_, voxel.lodMax_);
    EXPECT_EQ(readVoxel.lodMin_, voxel.lodMin_);
    EXPECT_EQ(readVoxel.resident_, voxel.resident_);
    const auto &readShape = read.description_->parts_[1];
    ASSERT_TRUE(readShape.shape_.has_value());
    EXPECT_EQ(readShape.id_, shape.id_);
    EXPECT_EQ(readShape.shape_->type_, shape.shape_->type_);
    EXPECT_EQ(readShape.shape_->params_, shape.shape_->params_);
    EXPECT_EQ(readShape.shape_->color_.red_, shape.shape_->color_.red_);
    EXPECT_EQ(readShape.shape_->color_.green_, shape.shape_->color_.green_);
    EXPECT_EQ(readShape.shape_->color_.blue_, shape.shape_->color_.blue_);
    EXPECT_EQ(readShape.shape_->color_.alpha_, shape.shape_->color_.alpha_);
    EXPECT_EQ(readShape.transform_.translation_, shape.transform_.translation_);
    EXPECT_EQ(readShape.rotationMode_, shape.rotationMode_);
    EXPECT_EQ(readShape.canvasSize_, shape.canvasSize_);
}

// The writer states a voxel part's anchor, CORNER included, and none for a
// shape part; the reader hands back what was written.
TEST_F(PrefabWriter, RoundTripsVoxelPartAnchor) {
    const std::string voxelPath = "/tmp/prefab_writer_anchor_part.vxs";
    IRAsset::DenseVoxelSet dense;
    dense.boundsMax_ = IRMath::ivec3(2);
    dense.voxels_.resize(dense.voxelCount());
    ASSERT_TRUE(IRAsset::saveDenseVoxelSet(voxelPath, dense).ok());

    IRPrefab::Prefab::PrefabDescription written;
    for (const auto &[id, anchor] :
         {std::pair{"centered", IRComponents::EntityAnchor::CENTER},
          std::pair{"cornered", IRComponents::EntityAnchor::CORNER},
          std::pair{"grounded", IRComponents::EntityAnchor::GROUND}}) {
        IRPrefab::Prefab::PrefabPartDescription part;
        part.id_ = id;
        part.voxelRef_ = voxelPath;
        part.anchor_ = anchor;
        written.parts_.push_back(part);
    }
    const std::string path = "/tmp/prefab_writer_anchor.prefab.lua";
    ASSERT_FALSE(IRPrefab::Prefab::writeManifest(path, written).has_value());

    const std::string text = IRUtility::readFile(path).value_or(std::string{});
    EXPECT_NE(text.find("anchor = 1,"), std::string::npos) << text;
    EXPECT_NE(text.find("anchor = 0,"), std::string::npos) << text;
    EXPECT_NE(text.find("anchor = 2,"), std::string::npos) << text;

    const IRPrefab::Prefab::ManifestResult read = IRPrefab::Prefab::readManifest(m_lua, path);
    ASSERT_TRUE(read.ok()) << read.error_;
    ASSERT_EQ(read.description_->parts_.size(), 3u);
    EXPECT_EQ(read.description_->parts_[0].anchor_, IRComponents::EntityAnchor::CENTER);
    EXPECT_EQ(read.description_->parts_[1].anchor_, IRComponents::EntityAnchor::CORNER);
    EXPECT_EQ(read.description_->parts_[2].anchor_, IRComponents::EntityAnchor::GROUND);

    IRPrefab::Prefab::PrefabDescription shapeOnly;
    IRPrefab::Prefab::PrefabPartDescription shape;
    shape.id_ = "marker";
    shape.shape_ = IRPrefab::Prefab::PrefabShapeDescription{};
    shape.anchor_ = IRComponents::EntityAnchor::CENTER;
    shapeOnly.parts_.push_back(shape);
    const std::string shapePath = "/tmp/prefab_writer_anchor_shape.prefab.lua";
    ASSERT_FALSE(IRPrefab::Prefab::writeManifest(shapePath, shapeOnly).has_value());
    const std::string shapeText = IRUtility::readFile(shapePath).value_or(std::string{});
    EXPECT_EQ(shapeText.find("anchor"), std::string::npos) << shapeText;
    EXPECT_TRUE(IRPrefab::Prefab::readManifest(m_lua, shapePath).ok());
}

// The editor's reader refuses an `anchor` that no voxel content would receive:
// on a bare part, and on the root, where the writer has no field to save it in.
TEST_F(PrefabWriter, ReaderRefusesAnAnchorWithNoVoxelContent) {
    const auto read = [&](const std::string &tag, const std::string &body) {
        const std::string path = "/tmp/prefab_writer_anchor_" + tag + ".prefab.lua";
        std::ofstream(path) << body;
        return IRPrefab::Prefab::readManifest(m_lua, path);
    };

    const IRPrefab::Prefab::ManifestResult bare =
        read("bare", "return { prefab_version = 2, parts = { { id = 'bare', anchor = 1 } } }\n");
    EXPECT_FALSE(bare.ok());
    EXPECT_NE(bare.error_.find("a bare part has none"), std::string::npos) << bare.error_;

    IRPrefab::Prefab::PrefabDescription written;
    IRPrefab::Prefab::PrefabPartDescription shape;
    shape.id_ = "marker";
    shape.shape_ = IRPrefab::Prefab::PrefabShapeDescription{};
    written.parts_.push_back(shape);
    const std::string controlPath = "/tmp/prefab_writer_anchor_root_control.prefab.lua";
    ASSERT_FALSE(IRPrefab::Prefab::writeManifest(controlPath, written).has_value());
    ASSERT_TRUE(IRPrefab::Prefab::readManifest(m_lua, controlPath).ok());

    std::string text = IRUtility::readFile(controlPath).value_or(std::string{});
    const std::string versionLine = "prefab_version = " + std::to_string(written.version_) + ",";
    const std::size_t at = text.find(versionLine);
    ASSERT_NE(at, std::string::npos) << text;
    text.insert(at + versionLine.size(), "\n  anchor = 1,");
    const IRPrefab::Prefab::ManifestResult root = read("root", text);
    EXPECT_FALSE(root.ok());
    EXPECT_NE(root.error_.find("root-level anchor"), std::string::npos) << root.error_;
}

TEST_F(PrefabWriter, RoundTripsComponents) {
    m_lua.lua().safe_script(
        "IRComponent.register('WrittenTag', { count = 1, label = 'a', offset = { type = 'vec3' } })"
    );
    IRPrefab::Prefab::PrefabDescription written;
    written.components_.push_back({"WrittenTag", "{ count = 3 }"});
    IRPrefab::Prefab::PrefabPartDescription part;
    part.id_ = "marker";
    part.shape_ = IRPrefab::Prefab::PrefabShapeDescription{};
    part.components_.push_back(
        {"WrittenTag", "{ label = \"x y\", offset = { x = 0.5, y = 2, z = -1 }, count = 9 }"}
    );
    written.parts_.push_back(part);

    const std::string path = "/tmp/prefab_writer_components.prefab.lua";
    const std::optional<std::string> writeError = IRPrefab::Prefab::writeManifest(path, written);
    ASSERT_FALSE(writeError.has_value()) << writeError.value_or("");

    const IRPrefab::Prefab::ManifestResult read = IRPrefab::Prefab::readManifest(m_lua, path);
    ASSERT_TRUE(read.ok()) << read.error_;
    ASSERT_EQ(read.description_->components_.size(), 1u);
    EXPECT_EQ(read.description_->components_[0].name_, "WrittenTag");
    EXPECT_EQ(read.description_->components_[0].fields_, "{ count = 3 }");
    ASSERT_EQ(read.description_->parts_.size(), 1u);
    ASSERT_EQ(read.description_->parts_[0].components_.size(), 1u);
    EXPECT_EQ(
        read.description_->parts_[0].components_[0].fields_,
        "{ count = 9, label = \"x y\", offset = { x = 0.5, y = 2, z = -1 } }"
    );
}

TEST_F(PrefabWriter, ComponentRecordBracketsNonIdentifierFieldNames) {
    m_lua.lua().safe_script("IRComponent.register('KeyedTag', { ['end'] = 1, ['max-value'] = 2 })");
    const IREntity::EntityId entity = IREntity::createEntity();
    IRVoxelEditor::ComponentRecord record = IRVoxelEditor::makeComponentRecord(m_lua, "KeyedTag");
    const std::optional<std::string> attachError =
        IRVoxelEditor::applyComponentRecord(m_lua, entity, record);
    ASSERT_FALSE(attachError.has_value()) << attachError.value_or("");
    ASSERT_EQ(record.fields_.size(), 2u);
    ASSERT_EQ(record.fields_[0].name_, "end");

    record.fields_[0].value_ = std::int32_t{7};
    const std::optional<std::string> editError =
        IRVoxelEditor::applyComponentRecord(m_lua, entity, record);
    ASSERT_FALSE(editError.has_value()) << editError.value_or("");
    const std::string literal = IRVoxelEditor::componentLiteral(record);
    EXPECT_EQ(literal, "{ [\"end\"] = 7, [\"max-value\"] = 2 }");

    IRPrefab::Prefab::PrefabDescription written;
    written.components_.push_back({"KeyedTag", literal});
    const std::string path = "/tmp/prefab_writer_keyed_components.prefab.lua";
    const std::optional<std::string> writeError = IRPrefab::Prefab::writeManifest(path, written);
    ASSERT_FALSE(writeError.has_value()) << writeError.value_or("");
    const IRPrefab::Prefab::ManifestResult read = IRPrefab::Prefab::readManifest(m_lua, path);
    ASSERT_TRUE(read.ok()) << read.error_;
    ASSERT_EQ(read.description_->components_.size(), 1u);
    EXPECT_EQ(read.description_->components_[0].fields_, literal);
}

TEST_F(PrefabWriter, ArrayFieldTakesASequenceAndListsAsOpaque) {
    m_lua.lua().safe_script(
        "IRComponent.register('ArrayTag', { hist = { type = 'float', count = 3 }, n = 1 })"
    );
    const auto validate = [this](const char *literal) {
        const sol::table fields = m_lua.lua().safe_script(std::string{"return "} + literal);
        return IRPrefab::Prefab::validateComponentFields("ArrayTag", fields).value_or("");
    };
    EXPECT_EQ(validate("{ hist = { 1, 2.5 } }"), "");
    for (const char *literal : {"{ hist = 1 }", "{ hist = { 1, 2, 3, 4 } }", "{ hist = { 'x' } }"})
        EXPECT_NE(validate(literal).find("a sequence of up to 3 float"), std::string::npos)
            << literal;

    const IRVoxelEditor::ComponentRecord record =
        IRVoxelEditor::makeComponentRecord(m_lua, "ArrayTag");
    ASSERT_EQ(record.fields_.size(), 2u);
    EXPECT_EQ(record.fields_[0].type_, IRScript::LuaFieldType::TABLE);
    EXPECT_EQ(record.fields_[1].type_, IRScript::LuaFieldType::INT32);
}

TEST_F(PrefabWriter, RejectsComponentFieldsThatAreNotATable) {
    IRPrefab::Prefab::PrefabDescription written;
    written.components_.push_back({"WrittenTag", "count = 3"});
    EXPECT_TRUE(
        IRPrefab::Prefab::writeManifest("/tmp/prefab_writer_bad_components.prefab.lua", written)
            .has_value()
    );
}

// The live scene a failed load must leave alone.
void addLiveShapePart(IRVoxelEditor::EntityScene &scene) {
    const IRPrefab::Prefab::PrefabShapeDescription liveShape{
        IRMath::SDF::ShapeType::BOX,
        vec4(2.0f, 3.0f, 4.0f, 0.0f),
        IRMath::Color{100, 120, 140, 255},
        IRMath::SDF::SHAPE_FLAG_VISIBLE
    };
    scene.addShapePart(liveShape, IRComponents::C_LocalTransform{vec3(1.0f, 2.0f, 3.0f)});
}

TEST_F(PrefabWriter, FailedEntitySceneLoadPreservesLiveScene) {
    IRVoxelEditor::EntityScene scene;
    addLiveShapePart(scene);
    const IREntity::EntityId originalRoot = scene.root();
    const IREntity::EntityId originalPart = scene.parts().front().entity_;

    IRPrefab::Prefab::PrefabDescription invalid;
    IRPrefab::Prefab::PrefabPartDescription missing;
    missing.id_ = "missing";
    missing.voxelRef_ = "/tmp/prefab_writer_missing_part.vxs";
    std::filesystem::remove(missing.voxelRef_);
    invalid.parts_.push_back(missing);
    const std::string path = "/tmp/prefab_writer_failed_load.prefab.lua";
    ASSERT_FALSE(IRPrefab::Prefab::writeManifest(path, invalid).has_value());

    const IRVoxelEditor::EntitySceneResult result =
        scene.load(m_lua, "/tmp", "prefab_writer_failed_load");
    EXPECT_FALSE(result.ok_);
    EXPECT_EQ(scene.root(), originalRoot);
    ASSERT_EQ(scene.parts().size(), 1u);
    EXPECT_EQ(scene.parts().front().entity_, originalPart);
    EXPECT_TRUE(IREntity::entityExists(originalRoot));
    EXPECT_TRUE(IREntity::entityExists(originalPart));
}

TEST_F(PrefabWriter, EntitySceneCenteringPredicateMatchesTheRevoxelizeGuard) {
    using IRComponents::anchorOffset;
    using IRComponents::EntityAnchor;
    const IRMath::ivec3 even(16);
    const IRMath::ivec3 odd(3, 5, 7);
    EXPECT_TRUE(
        IRVoxelEditor::boxIsCenteredOnOrigin(anchorOffset(EntityAnchor::CENTER, even), even)
    );
    EXPECT_TRUE(IRVoxelEditor::boxIsCenteredOnOrigin(anchorOffset(EntityAnchor::CENTER, odd), odd));
    EXPECT_FALSE(IRVoxelEditor::boxIsCenteredOnOrigin(vec3(0.0f), even));
    EXPECT_FALSE(
        IRVoxelEditor::boxIsCenteredOnOrigin(anchorOffset(EntityAnchor::GROUND, odd), odd)
    );
    // A corner-anchored set whose integer bounds are symmetric is centred.
    EXPECT_TRUE(IRVoxelEditor::boxIsCenteredOnOrigin(vec3(-1.0f, -2.0f, -3.0f), odd));
    // The integer bounds a CENTER set of even extent is saved with are not.
    EXPECT_FALSE(IRVoxelEditor::boxIsCenteredOnOrigin(vec3(-7.0f), even));
    EXPECT_TRUE(IRVoxelEditor::boxIsCenteredOnOrigin(vec3(5.0f), IRMath::ivec3(0)));
}

// A manifest asking for DETACHED_REVOXELIZE on a part whose voxels are not
// centred on its translation is refused, and the live scene stays. The same
// file loads once the part is CENTER, or once it asks for another mode.
TEST_F(PrefabWriter, EntitySceneLoadRefusesRevoxelizeOnAnUncenteredPart) {
    const std::string voxelPath = "/tmp/prefab_writer_uncentered_part.vxs";
    IRAsset::DenseVoxelSet dense;
    dense.boundsMax_ = IRMath::ivec3(4);
    dense.voxels_.resize(dense.voxelCount());
    ASSERT_TRUE(IRAsset::saveDenseVoxelSet(voxelPath, dense).ok());

    const auto writeScene = [&](const std::string &name,
                                IRComponents::EntityAnchor anchor,
                                IRComponents::RotationMode mode) {
        IRPrefab::Prefab::PrefabDescription description;
        IRPrefab::Prefab::PrefabPartDescription part;
        part.id_ = "spinner";
        part.voxelRef_ = voxelPath;
        part.anchor_ = anchor;
        part.rotationMode_ = mode;
        if (IRPrefab::RotationMode::ownsEntityCanvas(mode)) {
            part.canvasSize_ = IRMath::ivec2(32, 32);
        }
        description.parts_.push_back(part);
        ASSERT_FALSE(
            IRPrefab::Prefab::writeManifest("/tmp/" + name + ".prefab.lua", description).has_value()
        );
    };
    writeScene(
        "prefab_writer_revox_corner",
        IRComponents::EntityAnchor::CORNER,
        IRComponents::RotationMode::DETACHED_REVOXELIZE
    );
    writeScene(
        "prefab_writer_revox_center",
        IRComponents::EntityAnchor::CENTER,
        IRComponents::RotationMode::DETACHED_REVOXELIZE
    );
    writeScene(
        "prefab_writer_grid_corner",
        IRComponents::EntityAnchor::CORNER,
        IRComponents::RotationMode::GRID
    );

    IRVoxelEditor::EntityScene scene;
    addLiveShapePart(scene);
    const IREntity::EntityId originalRoot = scene.root();
    const IREntity::EntityId originalPart = scene.parts().front().entity_;
    const int voxelSetsBefore = IREntity::countComponents<IRComponents::C_VoxelSetNew>();

    const IRVoxelEditor::EntitySceneResult refused =
        scene.load(m_lua, "/tmp", "prefab_writer_revox_corner");
    EXPECT_FALSE(refused.ok_);
    EXPECT_NE(refused.error_.find("part 'spinner'"), std::string::npos) << refused.error_;
    EXPECT_NE(refused.error_.find("DETACHED_REVOXELIZE"), std::string::npos) << refused.error_;
    EXPECT_EQ(scene.root(), originalRoot);
    ASSERT_EQ(scene.parts().size(), 1u);
    EXPECT_EQ(scene.parts().front().entity_, originalPart);
    EXPECT_TRUE(IREntity::entityExists(originalRoot));
    EXPECT_TRUE(IREntity::entityExists(originalPart));
    EXPECT_EQ(IREntity::countComponents<IRComponents::C_VoxelSetNew>(), voxelSetsBefore)
        << "the refusal builds no replacement part";

    const IRVoxelEditor::EntitySceneResult centered =
        scene.load(m_lua, "/tmp", "prefab_writer_revox_center");
    ASSERT_TRUE(centered.ok_) << centered.error_;
    ASSERT_EQ(scene.parts().size(), 1u);
    EXPECT_EQ(scene.parts().front().mode_, IRComponents::RotationMode::DETACHED_REVOXELIZE);
    const auto &centeredSet =
        IREntity::getComponent<IRComponents::C_VoxelSetNew>(scene.parts().front().entity_);
    EXPECT_EQ(centeredSet.anchor_, IRComponents::EntityAnchor::CENTER);
    EXPECT_TRUE(IRVoxelEditor::voxelSetIsCentered(centeredSet));

    const IRVoxelEditor::EntitySceneResult grid =
        scene.load(m_lua, "/tmp", "prefab_writer_grid_corner");
    ASSERT_TRUE(grid.ok_) << grid.error_;
    const auto &cornerSet =
        IREntity::getComponent<IRComponents::C_VoxelSetNew>(scene.parts().front().entity_);
    EXPECT_EQ(cornerSet.anchor_, IRComponents::EntityAnchor::CORNER);
    EXPECT_FALSE(IRVoxelEditor::voxelSetIsCentered(cornerSet));
}

// A save writes each voxel part's live anchor, the copies an array makes carry
// their source's, and a reload rebuilds the part from the manifest's.
TEST_F(PrefabWriter, EntitySceneSaveAndCloneCarryThePartAnchor) {
    const std::string voxelPath = "/tmp/prefab_writer_scene_anchor_source.vxs";
    const IRMath::ivec3 size(4);
    IRAsset::DenseVoxelSet dense;
    dense.boundsMax_ = size;
    dense.voxels_.resize(dense.voxelCount());
    ASSERT_TRUE(IRAsset::saveDenseVoxelSet(voxelPath, dense).ok());
    IRPrefab::Prefab::PrefabDescription description;
    IRPrefab::Prefab::PrefabPartDescription part;
    part.id_ = "part_0";
    part.voxelRef_ = voxelPath;
    part.anchor_ = IRComponents::EntityAnchor::CENTER;
    description.parts_.push_back(part);
    ASSERT_FALSE(
        IRPrefab::Prefab::writeManifest(
            "/tmp/prefab_writer_scene_anchor_source.prefab.lua",
            description
        )
            .has_value()
    );

    IRVoxelEditor::EntityScene scene;
    ASSERT_TRUE(scene.load(m_lua, "/tmp", "prefab_writer_scene_anchor_source").ok_);
    const IRVoxelEditor::EntitySceneCloneResult clones = scene.cloneSelected(
        m_lua,
        {IRComponents::C_LocalTransform{vec3(8.0f, 0.0f, 0.0f)}},
        vec3(0.0f, 0.0f, 1.0f),
        0
    );
    ASSERT_EQ(clones.entities_.size(), 1u) << clones.error_;
    const auto &cloneSet =
        IREntity::getComponent<IRComponents::C_VoxelSetNew>(clones.entities_.front());
    EXPECT_EQ(cloneSet.anchor_, IRComponents::EntityAnchor::CENTER);
    EXPECT_EQ(cloneSet.size_, size);

    ASSERT_TRUE(scene.save("/tmp", "prefab_writer_scene_anchor").ok_);
    const IRPrefab::Prefab::ManifestResult read =
        IRPrefab::Prefab::readManifest(m_lua, "/tmp/prefab_writer_scene_anchor.prefab.lua");
    ASSERT_TRUE(read.ok()) << read.error_;
    ASSERT_EQ(read.description_->parts_.size(), 2u);
    EXPECT_EQ(read.description_->parts_[0].anchor_, IRComponents::EntityAnchor::CENTER);
    EXPECT_EQ(read.description_->parts_[1].anchor_, IRComponents::EntityAnchor::CENTER);

    IRVoxelEditor::EntityScene reloaded;
    ASSERT_TRUE(reloaded.load(m_lua, "/tmp", "prefab_writer_scene_anchor").ok_);
    ASSERT_EQ(reloaded.parts().size(), 2u);
    const auto &set =
        IREntity::getComponent<IRComponents::C_VoxelSetNew>(reloaded.parts().back().entity_);
    EXPECT_EQ(set.anchor_, IRComponents::EntityAnchor::CENTER);
    EXPECT_EQ(set.size_, size);
    EXPECT_EQ(set.stagedOrigin(), vec3(-1.5f));
}

TEST_F(PrefabWriter, EntitySceneLoadWithThrowingComponentFactoryPreservesLiveScene) {
    IRVoxelEditor::EntityScene scene;
    addLiveShapePart(scene);
    const IREntity::EntityId originalRoot = scene.root();
    const IREntity::EntityId originalPart = scene.parts().front().entity_;

    // No validator, so the manifest read accepts the entry and the factory
    // refuses it only when the load applies it.
    m_lua.lua().safe_script("IRComponent.register('AcceptedTag', { count = 1 })");
    IRPrefab::Prefab::registerComponentFactory(
        "RefusingTag",
        [](IREntity::EntityId, const sol::table &) {
            throw std::runtime_error("refuses every table");
        }
    );

    IRPrefab::Prefab::PrefabDescription refused;
    refused.components_.push_back({"AcceptedTag", "{ count = 3 }"});
    for (const char *id : {"first", "second"}) {
        IRPrefab::Prefab::PrefabPartDescription part;
        part.id_ = id;
        part.shape_ = IRPrefab::Prefab::PrefabShapeDescription{};
        refused.parts_.push_back(part);
    }
    refused.parts_.back().components_.push_back({"RefusingTag", "{}"});
    const std::string path = "/tmp/prefab_writer_refused_component.prefab.lua";
    ASSERT_FALSE(IRPrefab::Prefab::writeManifest(path, refused).has_value());
    ASSERT_TRUE(IRPrefab::Prefab::readManifest(m_lua, path).ok());

    const IRVoxelEditor::EntitySceneResult result =
        scene.load(m_lua, "/tmp", "prefab_writer_refused_component");
    EXPECT_FALSE(result.ok_);
    EXPECT_NE(result.error_.find("'RefusingTag' factory failed"), std::string::npos)
        << result.error_;
    EXPECT_EQ(scene.root(), originalRoot);
    ASSERT_EQ(scene.parts().size(), 1u);
    EXPECT_EQ(scene.parts().front().entity_, originalPart);
    EXPECT_TRUE(scene.targetComponents(IRVoxelEditor::kEntitySceneRootTarget)->empty());

    // The refused replacement is marked; the drain leaves only the live scene.
    m_entity_manager.destroyMarkedEntities();
    EXPECT_TRUE(IREntity::entityExists(originalRoot));
    EXPECT_TRUE(IREntity::entityExists(originalPart));
    EXPECT_EQ(IREntity::countComponents<IRComponents::C_ShapeDescriptor>(), 1);
}

TEST_F(PrefabWriter, EntitySceneRemoveVoxelPartRestoresOwnedStateAndOrder) {
    const std::string voxelPath = "/tmp/prefab_writer_remove_part.vxs";
    IRAsset::DenseVoxelSet dense;
    dense.boundsMax_ = IRMath::ivec3(2, 2, 2);
    dense.voxels_.resize(8);
    dense.voxels_[3].color_ = IRMath::Color{11, 22, 33, 255};
    ASSERT_TRUE(IRAsset::saveDenseVoxelSet(voxelPath, dense).ok());

    IRPrefab::Prefab::PrefabDescription description;
    IRPrefab::Prefab::PrefabPartDescription voxel;
    voxel.id_ = "voxel_part";
    voxel.voxelRef_ = voxelPath;
    voxel.transform_.translation_ = vec3(3.0f, 4.0f, 5.0f);
    voxel.lodMin_ = IRRender::LodLevel::LOD_3;
    voxel.lodMax_ = IRRender::LodLevel::LOD_1;
    description.parts_.push_back(voxel);
    IRPrefab::Prefab::PrefabPartDescription shape;
    shape.id_ = "shape_part";
    shape.shape_ = IRPrefab::Prefab::PrefabShapeDescription{};
    description.parts_.push_back(shape);
    ASSERT_FALSE(
        IRPrefab::Prefab::writeManifest("/tmp/prefab_writer_remove_part.prefab.lua", description)
            .has_value()
    );

    IRVoxelEditor::EntityScene scene;
    ASSERT_TRUE(scene.load(m_lua, "/tmp", "prefab_writer_remove_part").ok_);
    int factoryCalls = 0;
    IRPrefab::Prefab::registerComponentFactory(
        "ReplayTag",
        [&](IREntity::EntityId, const sol::table &) { ++factoryCalls; }
    );
    IRVoxelEditor::ComponentRecord record = IRVoxelEditor::makeComponentRecord(m_lua, "ReplayTag");
    ASSERT_FALSE(
        IRVoxelEditor::applyComponentRecord(m_lua, scene.parts().front().entity_, record)
            .has_value()
    );
    scene.targetComponents(0)->push_back(record);
    const IREntity::EntityId removedEntity = scene.parts().front().entity_;

    std::optional<IRVoxelEditor::RemovedEditorPart> removed = scene.removeSelectedPart();
    ASSERT_TRUE(removed.has_value());
    EXPECT_EQ(scene.parts().size(), 1u);
    EXPECT_EQ(scene.parts().front().id_, "shape_part");

    const IRVoxelEditor::EntitySceneRestoreResult restored = scene.restorePart(m_lua, *removed);
    ASSERT_TRUE(restored.ok()) << restored.error_;
    ASSERT_EQ(scene.parts().size(), 2u);
    EXPECT_EQ(scene.parts().front().id_, "voxel_part");
    EXPECT_EQ(scene.selectedIndex(), 0);
    EXPECT_NE(restored.entity_, removedEntity);
    EXPECT_EQ(factoryCalls, 2);
    const auto &transform =
        IREntity::getComponent<IRComponents::C_LocalTransform>(restored.entity_);
    EXPECT_EQ(transform.translation_, vec3(3.0f, 4.0f, 5.0f));
    const auto &set = IREntity::getComponent<IRComponents::C_VoxelSetNew>(restored.entity_);
    ASSERT_EQ(set.authoredRecords().size(), 8u);
    EXPECT_EQ(set.authoredRecords()[3].color_.red_, 11);
    EXPECT_EQ(set.authoredRecords()[3].color_.green_, 22);
    EXPECT_EQ(set.authoredRecords()[3].color_.blue_, 33);
    EXPECT_EQ(set.authoredRecords()[3].color_.alpha_, 255);
    EXPECT_EQ(set.lodMin_, IRRender::LodLevel::LOD_3);
    EXPECT_EQ(set.lodMax_, IRRender::LodLevel::LOD_1);
}

TEST_F(PrefabWriter, EntitySceneRemoveShapePartRestoresGroupMetadata) {
    IRVoxelEditor::EntityScene scene;
    addLiveShapePart(scene);
    const std::vector<IRComponents::C_LocalTransform> offsets = {
        IRComponents::C_LocalTransform{vec3(2.0f, 0.0f, 0.0f)},
        IRComponents::C_LocalTransform{vec3(-2.0f, 0.0f, 0.0f)}
    };
    const IRVoxelEditor::EntitySceneCloneResult clones =
        scene.cloneSelected(m_lua, offsets, vec3(0.0f, 1.0f, 0.0f), 2);
    ASSERT_TRUE(clones.error_.empty()) << clones.error_;
    ASSERT_EQ(scene.parts().size(), 3u);
    const IRVoxelEditor::EditorPart expected = scene.parts().back();

    std::optional<IRVoxelEditor::RemovedEditorPart> removed = scene.removeSelectedPart();
    ASSERT_TRUE(removed.has_value());
    ASSERT_EQ(scene.parts().size(), 2u);
    const IRVoxelEditor::EntitySceneRestoreResult restored = scene.restorePart(m_lua, *removed);
    ASSERT_TRUE(restored.ok()) << restored.error_;
    ASSERT_EQ(scene.parts().size(), 3u);
    const IRVoxelEditor::EditorPart &actual = scene.parts().back();
    EXPECT_EQ(actual.id_, expected.id_);
    EXPECT_EQ(actual.groupId_, expected.groupId_);
    EXPECT_EQ(actual.groupAxis_, expected.groupAxis_);
    EXPECT_EQ(actual.rotationalOrder_, expected.rotationalOrder_);
    EXPECT_TRUE(IREntity::entityExists(scene.root()));
}

TEST_F(PrefabWriter, EntitySceneRemovePartFailedRestoreKeepsSnapshotAndRoot) {
    IRVoxelEditor::EntityScene scene;
    addLiveShapePart(scene);
    IRVoxelEditor::ComponentRecord record =
        IRVoxelEditor::makeComponentRecord(m_lua, "RefusingRestoreTag");
    scene.targetComponents(0)->push_back(record);
    std::optional<IRVoxelEditor::RemovedEditorPart> removed = scene.removeSelectedPart();
    ASSERT_TRUE(removed.has_value());
    const IREntity::EntityId root = scene.root();

    IRPrefab::Prefab::registerComponentFactory(
        "RefusingRestoreTag",
        [](IREntity::EntityId, const sol::table &) { throw std::runtime_error("restore refused"); }
    );
    const IRVoxelEditor::EntitySceneRestoreResult restored = scene.restorePart(m_lua, *removed);
    EXPECT_FALSE(restored.ok());
    EXPECT_NE(restored.error_.find("restore refused"), std::string::npos) << restored.error_;
    EXPECT_TRUE(scene.parts().empty());
    EXPECT_TRUE(IREntity::entityExists(root));
    EXPECT_EQ(removed->part_.id_, "part_0");
    m_entity_manager.destroyMarkedEntities();
    EXPECT_EQ(IREntity::countComponents<IRComponents::C_ShapeDescriptor>(), 0);
}

TEST_F(PrefabWriter, EntitySceneRemovePartWithoutSelectionPreservesRoot) {
    IRVoxelEditor::EntityScene scene;
    scene.begin();
    const IREntity::EntityId root = scene.root();
    EXPECT_FALSE(scene.removeSelectedPart().has_value());
    EXPECT_TRUE(IREntity::entityExists(root));
}

TEST_F(PrefabWriter, V1ReadStillLoads) {
    PrefabFiles fixture = writeFixtureSet(
        "writer_v1_compat",
        "return { prefab_version = 1, voxel_ref = '/tmp/prefab_test_writer_v1_compat.vxs' }\n"
    );
    IRPrefab::Prefab::registerPrefab("writer_v1_compat", fixture.prefab_path_);

    const IRPrefab::Prefab::SpawnResult loaded =
        IRPrefab::Prefab::spawnPrefab(m_lua, "writer_v1_compat", vec3(0.0f));
    EXPECT_NE(loaded.entity_, IREntity::kNullEntity) << loaded.error_;
}

TEST_F(PrefabWriter, EntitySceneReparentPreservesWorldAndRejectsCycles) {
    IRVoxelEditor::EntityScene scene;
    IRComponents::C_LocalTransform parentTransform{vec3(10.0f, 0.0f, 0.0f)};
    parentTransform.rotation_ = IRMath::quatAxisAngle(vec3(0.0f, 0.0f, 1.0f), IRMath::kPi * 0.5f);
    parentTransform.scale_ = vec3(2.0f);
    const auto parent = scene.addShapePart({}, parentTransform);
    const auto child =
        scene.addShapePart({}, IRComponents::C_LocalTransform{vec3(10.0f, 3.0f, 0.0f)});
    const auto attached = scene.reparentPart("part_1", "part_0");
    ASSERT_TRUE(attached.ok_) << attached.error_;
    const auto childLocal = IREntity::getComponent<IRComponents::C_LocalTransform>(child);
    EXPECT_NEAR(childLocal.translation_.x, 1.5f, 0.0001f);
    EXPECT_NEAR(childLocal.translation_.y, 0.0f, 0.0001f);
    EXPECT_EQ(childLocal.scale_, vec3(0.5f));
    EXPECT_EQ(m_entity_manager.getChildren(parent), std::vector<IREntity::EntityId>{child});
    EXPECT_FALSE(scene.reparentPart("part_0", "part_1").ok_);
    EXPECT_FALSE(scene.reparentPart("part_1", "part_1").ok_);
    EXPECT_FALSE(scene.reparentPart("part_1", "missing").ok_);
    EXPECT_EQ(scene.parts()[0].parentId_, "");
    EXPECT_EQ(scene.parts()[1].parentId_, "part_0");
    ASSERT_TRUE(scene.reparentPart("part_1", "").ok_);
    const auto detached = IREntity::getComponent<IRComponents::C_LocalTransform>(child);
    EXPECT_NEAR(detached.translation_.x, 10.0f, 0.0001f);
    EXPECT_NEAR(detached.translation_.y, 3.0f, 0.0001f);
    EXPECT_NEAR(detached.rotation_.w, 1.0f, 0.0001f);
    EXPECT_EQ(detached.scale_, vec3(1.0f));
    parentTransform.scale_ = vec3(0.0f);
    IREntity::setComponent(parent, parentTransform);
    EXPECT_FALSE(scene.reparentPart("part_1", "part_0").ok_);
    EXPECT_EQ(scene.findPart("part_1")->parentId_, "");
    ASSERT_TRUE(scene.reparentPart("part_1", "part_0", false).ok_);
    EXPECT_EQ(
        IREntity::getComponent<IRComponents::C_LocalTransform>(child).translation_,
        detached.translation_
    );
    scene.clear();
}

TEST_F(PrefabWriter, EntitySceneHierarchyRoundTripCloneAndRemovalUndo) {
    IRVoxelEditor::EntityScene scene;
    scene.addShapePart({}, IRComponents::C_LocalTransform{vec3(4.0f, 0.0f, 0.0f)});
    const auto child =
        scene.addShapePart({}, IRComponents::C_LocalTransform{vec3(7.0f, 0.0f, 0.0f)});
    ASSERT_TRUE(scene.reparentPart("part_1", "part_0").ok_);
    const auto saved = scene.save("/tmp", "prefab_writer_nested_scene");
    ASSERT_TRUE(saved.ok_) << saved.error_;
    const auto manifest =
        IRPrefab::Prefab::readManifest(m_lua, "/tmp/prefab_writer_nested_scene.prefab.lua");
    ASSERT_TRUE(manifest.ok()) << manifest.error_;
    EXPECT_EQ(manifest.description_->version_, 3);
    EXPECT_EQ(manifest.description_->parts_[1].parentId_, "part_0");
    EXPECT_EQ(manifest.description_->parts_[1].transform_.translation_, vec3(3.0f, 0.0f, 0.0f));
    IRVoxelEditor::EntityScene loaded;
    ASSERT_TRUE(loaded.load(m_lua, "/tmp", "prefab_writer_nested_scene").ok_);
    EXPECT_EQ(loaded.parts()[1].parentId_, "part_0");
    EXPECT_EQ(
        m_entity_manager.getChildren(loaded.parts()[0].entity_),
        std::vector<IREntity::EntityId>{loaded.parts()[1].entity_}
    );
    scene.select(1, false);
    const auto clones = scene.cloneSelected(
        m_lua,
        {IRComponents::C_LocalTransform{vec3(0.0f, 2.0f, 0.0f)}},
        vec3(0.0f, 0.0f, 1.0f),
        0
    );
    ASSERT_TRUE(clones.error_.empty()) << clones.error_;
    ASSERT_EQ(clones.entities_.size(), 1u);
    EXPECT_EQ(scene.parts().back().parentId_, "part_0");
    scene.select(0, false);
    const auto removed = scene.removeSelectedPart();
    ASSERT_TRUE(removed.has_value());
    EXPECT_TRUE(IREntity::entityExists(child));
    EXPECT_EQ(scene.findPart("part_1")->parentId_, "");
    EXPECT_EQ(
        IREntity::getComponent<IRComponents::C_LocalTransform>(child).translation_,
        vec3(7.0f, 0.0f, 0.0f)
    );
    const auto restored = scene.restorePart(m_lua, *removed);
    ASSERT_TRUE(restored.ok()) << restored.error_;
    EXPECT_EQ(scene.findPart("part_1")->parentId_, "part_0");
    EXPECT_EQ(scene.findPart("part_2")->parentId_, "part_0");
    EXPECT_EQ(
        IREntity::getComponent<IRComponents::C_LocalTransform>(child).translation_,
        vec3(3.0f, 0.0f, 0.0f)
    );
    EXPECT_EQ(m_entity_manager.getChildren(restored.entity_).size(), 2u);
    loaded.clear();
    scene.clear();
}

TEST_F(PrefabWriter, HierarchyWriterRejectsMissingParentAndCycleBeforeWriting) {
    IRPrefab::Prefab::PrefabDescription description;
    IRPrefab::Prefab::PrefabPartDescription part;
    part.id_ = "child";
    part.parentId_ = "missing";
    part.shape_ = IRPrefab::Prefab::PrefabShapeDescription{};
    description.parts_.push_back(part);
    const std::string path = "/tmp/prefab_writer_invalid_hierarchy.prefab.lua";
    const auto missing = IRPrefab::Prefab::writeManifest(path, description);
    ASSERT_TRUE(missing.has_value());
    EXPECT_NE(missing->find("missing parent"), std::string::npos);
    description.parts_[0].parentId_ = "child";
    const auto cycle = IRPrefab::Prefab::writeManifest(path, description);
    ASSERT_TRUE(cycle.has_value());
    EXPECT_NE(cycle->find("cycle"), std::string::npos);
}

TEST_F(PrefabWriter, EntitySceneAdoptsExistingVoxelAssetWithoutReplacingIt) {
    const auto source = IREntity::createEntity(
        IRComponents::C_LocalTransform{vec3(4.0f, -3.0f, 2.0f)},
        IRComponents::C_VoxelSetNew{
            IRComponents::C_VoxelSetNew::StagedInit{},
            IRMath::ivec3(3, 2, 4),
            IRMath::ivec3(0),
            std::vector<IRComponents::C_Voxel>(24),
            IREntity::kNullEntity,
            IRComponents::EntityAnchor::CORNER
        }
    );
    auto &set = IREntity::getComponent<IRComponents::C_VoxelSetNew>(source);
    set.pendingVoxels()[5].color_ = IRMath::Color{21, 42, 63, 255};
    set.pendingVoxels()[5].bone_id_ = 7;
    set.lodMax_ = IRRender::LodLevel::LOD_1;
    set.lodMin_ = IRRender::LodLevel::LOD_3;
    IRVoxelEditor::EntityScene scene;
    ASSERT_EQ(scene.adoptVoxelPart(source), source);
    ASSERT_EQ(scene.parts().size(), 1u);
    EXPECT_EQ(scene.parts()[0].entity_, source);
    EXPECT_EQ(scene.parts()[0].lodMax_, IRRender::LodLevel::LOD_1);
    EXPECT_EQ(scene.parts()[0].lodMin_, IRRender::LodLevel::LOD_3);
    EXPECT_EQ(
        IREntity::getComponent<IRComponents::C_LocalTransform>(source).translation_,
        vec3(4.0f, -3.0f, 2.0f)
    );
    const auto &adopted = IREntity::getComponent<IRComponents::C_VoxelSetNew>(source);
    EXPECT_EQ(adopted.anchor_, IRComponents::EntityAnchor::CORNER);
    EXPECT_EQ(adopted.pendingVoxels()[5].bone_id_, 7u);
    EXPECT_EQ(adopted.pendingVoxels()[5].color_.red_, 21);
    EXPECT_EQ(adopted.pendingVoxels()[5].color_.green_, 42);
    EXPECT_EQ(adopted.pendingVoxels()[5].color_.blue_, 63);
    EXPECT_EQ(adopted.pendingVoxels()[5].color_.alpha_, 255);
    EXPECT_EQ(scene.adoptVoxelPart(source), IREntity::kNullEntity);
    scene.addShapePart({}, IRComponents::C_LocalTransform{vec3(0.0f)});
    EXPECT_EQ(scene.parts().size(), 2u);
    ASSERT_TRUE(scene.save("/tmp", "prefab_adopt_existing").ok_);
    IRVoxelEditor::EntityScene loaded;
    ASSERT_TRUE(loaded.load(m_lua, "/tmp", "prefab_adopt_existing").ok_);
    ASSERT_EQ(loaded.parts().size(), 2u);
    const auto &restored =
        IREntity::getComponent<IRComponents::C_VoxelSetNew>(loaded.parts()[0].entity_);
    EXPECT_EQ(restored.size_, IRMath::ivec3(3, 2, 4));
    EXPECT_EQ(restored.anchor_, IRComponents::EntityAnchor::CORNER);
    EXPECT_EQ(restored.pendingVoxels()[5].bone_id_, 7u);
    EXPECT_EQ(restored.pendingVoxels()[5].color_.red_, 21);
    EXPECT_EQ(restored.pendingVoxels()[5].color_.green_, 42);
    EXPECT_EQ(restored.pendingVoxels()[5].color_.blue_, 63);
    EXPECT_EQ(restored.pendingVoxels()[5].color_.alpha_, 255);
    loaded.clear();
    scene.clear();
}

} // namespace
