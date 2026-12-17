#include <gtest/gtest.h>

#include <irreden/ir_entity.hpp>
#include <irreden/ir_system.hpp>
#include <irreden/entity/entity_manager.hpp>
#include <irreden/render/layout.hpp>
#include <irreden/script/lua_script.hpp>

#include <sol/sol.hpp>

#include <cstdint>
#include <string>
#include <string_view>

namespace {

class LuaLayoutBindings : public testing::Test {
  protected:
    LuaLayoutBindings() {
        m_lua.bindLuaDrivenEcs();
    }

    void TearDown() override {
        m_entityManager.destroyAllEntities();
    }

    void run(const char *script) {
        auto result = m_lua.lua().safe_script(script, sol::script_pass_on_error);
        ASSERT_TRUE(result.valid()) << result.get<sol::error>().what();
    }

    std::string error(const char *script) {
        auto result = m_lua.lua().safe_script(script, sol::script_pass_on_error);
        EXPECT_FALSE(result.valid());
        if (result.valid()) {
            return {};
        }
        sol::error failure = result;
        return failure.what();
    }

    template <typename T> T value(const char *name) {
        return m_lua.lua()[name].get<T>();
    }

    IRScript::LuaScript m_lua;
    IREntity::EntityManager m_entityManager;
    IRSystem::SystemManager m_systemManager;
};

TEST_F(LuaLayoutBindings, BuildsComputesSerializesAndRestoresFourLeaves) {
    run(R"lua(
        fixed = function(value, minPx, maxPx)
            return { mode = IRLayout.SizeMode.FIXED_PX, value = value,
                     minPx = minPx, maxPx = maxPx }
        end
        fraction = function(value)
            return { mode = IRLayout.SizeMode.FRACTION, value = value }
        end
        catalog = IRGui.makePanel(0, 0, 1, 1, "CATALOG")
        details = IRGui.makePanel(0, 0, 1, 1, "DETAILS")
        assets = IRGui.makePanel(0, 0, 1, 1, "ASSETS")
        log = IRGui.makePanel(0, 0, 1, 1, "LOG")
        root = IRLayout.makeRow(nil, fraction(1), "root")
        IRLayout.makeLeaf(root, fixed(30, 10, 80), catalog, "catalog")
        right = IRLayout.makeColumn(root, fraction(1), "right")
        top = IRLayout.makeRow(right, fraction(1), "top")
        IRLayout.makeLeaf(top, fraction(1), details, "details")
        IRLayout.makeLeaf(top, fixed(20, 10, 60), assets, "assets")
        IRLayout.makeLeaf(right, fixed(30, 10, 80), log, "log")
        IRLayout.buildSplitters()
        IRLayout.setRoot(root, 0, 0, 100, 100)
    )lua");

    IRPrefab::Layout::compute();
    run(R"lua(
        x0, y0, w0, h0 = IRLayout.leafRect(catalog)
        saved = IRLayout.serialize()
        changed = saved:gsub('"p":0,"i":0,"a":30,"b":64',
                             '"p":0,"i":0,"a":40,"b":54')
        restored = IRLayout.deserialize(changed)
        revision0 = IRLayout.revision()
    )lua");
    EXPECT_EQ(value<int>("x0"), 0);
    EXPECT_EQ(value<int>("y0"), 0);
    EXPECT_EQ(value<int>("w0"), 30);
    EXPECT_EQ(value<int>("h0"), 100);
    EXPECT_TRUE(value<bool>("restored"));

    IRPrefab::Layout::compute();
    run(R"lua(
        x1, y1, w1, h1 = IRLayout.leafRect(catalog)
        revision1 = IRLayout.revision()
    )lua");
    EXPECT_EQ(value<int>("w1"), 40);
    EXPECT_EQ(value<int>("h1"), 100);
    EXPECT_GT(value<std::uint64_t>("revision1"), value<std::uint64_t>("revision0"));

    run("roundTrip = IRLayout.deserialize(saved)");
    ASSERT_TRUE(value<bool>("roundTrip"));
    IRPrefab::Layout::compute();
    run("x2, y2, w2, h2 = IRLayout.leafRect(catalog)");
    EXPECT_EQ(value<int>("w2"), 30);
}

TEST_F(LuaLayoutBindings, ResponsiveSplitSurvivesDragShrinkAndRestore) {
    run(R"lua(
        local fraction = { mode = IRLayout.SizeMode.FRACTION, value = 1, minPx = 40 }
        local fixed = { mode = IRLayout.SizeMode.FIXED_PX, value = 30, minPx = 10, maxPx = 80 }
        root = IRLayout.makeRow(nil, fraction, "root")
        left = IRLayout.makeLeaf(root, fixed, IRGui.makePanel(0, 0, 1, 1, "L"), "left")
        right = IRLayout.makeLeaf(root, fraction, IRGui.makePanel(0, 0, 1, 1, "R"), "right")
        IRLayout.buildSplitters()
    )lua");
    using namespace IRPrefab::Layout;
    const int root = value<int>("root");
    const int left = value<int>("left");
    const int right = value<int>("right");
    setRoot(root, {0, 0}, {120, 100}, true);
    compute();
    beginSplitterDrag(root, 0, {30, 0});
    updateSplitterDrag({50, 0});
    endSplitterDrag();
    compute();
    EXPECT_EQ(getNode(left).size_.x, 50);
    ASSERT_TRUE(deserialize(serialize()));
    setRoot(root, {0, 0}, {70, 100}, true);
    compute();
    EXPECT_EQ(getNode(left).size_.x, 70 - kSplitterThickness - 40);
    EXPECT_EQ(getNode(right).size_.x, 40);
    setRoot(root, {0, 0}, {180, 100}, true);
    compute();
    EXPECT_EQ(getNode(left).size_.x, 50);
    EXPECT_EQ(getNode(right).size_.x, 180 - kSplitterThickness - 50);
}

TEST_F(LuaLayoutBindings, RejectsMalformedBuilderCallsBeforeMutation) {
    run(R"lua(
        panel = IRGui.makePanel(0, 0, 10, 10, "PANEL")
        unattached = IRGui.makePanel(0, 0, 10, 10, "UNATTACHED")
        root = IRLayout.makeRow(nil,
            { mode = IRLayout.SizeMode.FRACTION, value = 1 }, "root")
        leaf = IRLayout.makeLeaf(root,
            { mode = IRLayout.SizeMode.FIXED_PX, value = 10 }, panel, "panel")
    )lua");
    m_lua.lua()["nonWidget"] = static_cast<lua_Integer>(IREntity::createEntity());
    const std::size_t nodesBefore = IRPrefab::Layout::getLayout().nodes_.size();
    const auto entitiesBefore = m_entityManager.getLiveEntityCount();
    const auto expectRefusal = [&](const char *script) {
        EXPECT_FALSE(error(script).empty()) << script;
        EXPECT_EQ(IRPrefab::Layout::getLayout().nodes_.size(), nodesBefore);
        EXPECT_EQ(m_entityManager.getLiveEntityCount(), entitiesBefore);
    };

    expectRefusal("IRLayout.makeRow(leaf, { mode = 1, value = 1 })");
    expectRefusal("IRLayout.makeLeaf(root, { mode = 0, value = 10 }, panel)");
    expectRefusal("IRLayout.makeColumn(root, { mode = 99, value = 1 })");
    expectRefusal("IRLayout.makeRow(root, { mode = 'FRACTION', value = 1 })");
    expectRefusal("IRLayout.makeRow(root, { value = 1 })");
    expectRefusal("IRLayout.makeRow(root, { mode = 1.7, value = 1 })");
    expectRefusal("IRLayout.makeRow(1.5, { mode = 1, value = 1 })");
    expectRefusal("IRLayout.makeRow(nil, { mode = 1, value = 1 })");
    expectRefusal("IRLayout.makeRow(root, { mode = 0, value = 0 })");
    expectRefusal("IRLayout.makeRow(root, { mode = 0, value = 1, minPx = 5, maxPx = 4 })");
    expectRefusal("IRLayout.setRoot(root, 0, 0, 0, 10)");
    expectRefusal("IRLayout.setRoot(99, 0, 0, 10, 10)");
    expectRefusal("IRLayout.leafRect(unattached)");
    expectRefusal("IRLayout.makeLeaf(root, { mode = 1, value = 1 }, nonWidget)");

    run("IRLayout.buildSplitters()");
    const auto entitiesAfterBuild = m_entityManager.getLiveEntityCount();
    EXPECT_NE(error("IRLayout.buildSplitters()").find("only once"), std::string::npos);
    EXPECT_NE(
        error("IRLayout.makeRow(root, { mode = 1, value = 1 })").find("after buildSplitters"),
        std::string::npos
    );
    EXPECT_EQ(m_entityManager.getLiveEntityCount(), entitiesAfterBuild);
}

TEST_F(LuaLayoutBindings, CorruptRestoreIsFailureAtomic) {
    run(R"lua(
        left = IRGui.makePanel(0, 0, 10, 10, "LEFT")
        right = IRGui.makePanel(0, 0, 10, 10, "RIGHT")
        root = IRLayout.makeRow(nil, { mode = IRLayout.SizeMode.FRACTION, value = 1 })
        IRLayout.makeLeaf(root, { mode = IRLayout.SizeMode.FIXED_PX, value = 30 }, left)
        IRLayout.makeLeaf(root, { mode = IRLayout.SizeMode.FRACTION, value = 1 }, right)
        IRLayout.buildSplitters()
        IRLayout.setRoot(root, 0, 0, 100, 40)
    )lua");
    IRPrefab::Layout::compute();
    run(R"lua(
        before = IRLayout.serialize()
        _, _, widthBefore = IRLayout.leafRect(left)
        revisionBefore = IRLayout.revision()
        bad = before:gsub('"a":%d+', '"a":45', 1):gsub(']}$', ',{"p":0,"i":1,"a":12}]}')
        accepted = IRLayout.deserialize(bad)
    )lua");
    IRPrefab::Layout::compute();
    run(R"lua(
        after = IRLayout.serialize()
        _, _, widthAfter = IRLayout.leafRect(left)
        revisionAfter = IRLayout.revision()
    )lua");
    EXPECT_FALSE(value<bool>("accepted"));
    EXPECT_EQ(value<int>("widthBefore"), 30);
    EXPECT_EQ(value<int>("widthAfter"), 30);
    EXPECT_EQ(value<std::uint64_t>("revisionAfter"), value<std::uint64_t>("revisionBefore"));
    EXPECT_EQ(value<std::string>("after"), value<std::string>("before"));
}

constexpr const char *kFourLeafLayoutScript = R"lua(
    fixed = function(value, minPx, maxPx)
        return { mode = IRLayout.SizeMode.FIXED_PX, value = value,
                 minPx = minPx, maxPx = maxPx }
    end
    fraction = function(value)
        return { mode = IRLayout.SizeMode.FRACTION, value = value }
    end
    catalog = IRGui.makePanel(0, 0, 1, 1, "CATALOG")
    details = IRGui.makePanel(0, 0, 1, 1, "DETAILS")
    assets = IRGui.makePanel(0, 0, 1, 1, "ASSETS")
    log = IRGui.makePanel(0, 0, 1, 1, "LOG")
    root = IRLayout.makeRow(nil, fraction(1), "root")
    IRLayout.makeLeaf(root, fixed(30, 10, 80), catalog, "catalog")
    right = IRLayout.makeColumn(root, fraction(1), "right")
    top = IRLayout.makeRow(right, fraction(1), "top")
    IRLayout.makeLeaf(top, fraction(1), details, "details")
    IRLayout.makeLeaf(top, fixed(20, 10, 60), assets, "assets")
    IRLayout.makeLeaf(right, fixed(30, 10, 80), log, "log")
    IRLayout.buildSplitters()
    IRLayout.setRoot(root, 0, 0, 100, 100)
)lua";

// The wire format the launcher persists; changing it orphans saved layouts.
constexpr const char *kFrozenFourLeafLayout =
    R"json({"v":1,"leafSizes":[{"id":"catalog","w":30,"h":100},{"id":"details","w":38,"h":64},{"id":"assets","w":20,"h":64},{"id":"log","w":64,"h":30}],"splitters":[{"p":0,"i":0,"a":30,"b":64},{"p":2,"i":0,"a":64,"b":30},{"p":3,"i":0,"a":38,"b":20}]})json";

TEST_F(LuaLayoutBindings, FrozenWireFormatRestoresAndReserializesByteIdentical) {
    run(kFourLeafLayoutScript);
    IRPrefab::Layout::compute();
    ASSERT_TRUE(IRPrefab::Layout::deserialize(kFrozenFourLeafLayout));
    IRPrefab::Layout::compute();
    EXPECT_EQ(IRPrefab::Layout::serialize(), kFrozenFourLeafLayout);
}

std::string replaced(std::string text, std::string_view from, std::string_view to) {
    const std::size_t at = text.find(from);
    EXPECT_NE(at, std::string::npos) << from;
    if (at != std::string::npos) {
        text.replace(at, from.size(), to);
    }
    return text;
}

TEST_F(LuaLayoutBindings, RestoreKeepsTheScannersStrictness) {
    run(kFourLeafLayoutScript);
    IRPrefab::Layout::compute();
    const std::string before = IRPrefab::Layout::serialize();
    const std::string frozen = kFrozenFourLeafLayout;

    const std::string rejected[] = {
        replaced(frozen, "\"v\":1", "\"v\":2"),
        replaced(frozen, ",{\"p\":3,\"i\":0,\"a\":38,\"b\":20}", ""),
        replaced(frozen, "]}", ",{\"p\":3,\"i\":1,\"a\":5,\"b\":5}]}"),
        replaced(
            frozen,
            "{\"p\":0,\"i\":0,\"a\":30,\"b\":64},{\"p\":2,\"i\":0,\"a\":64,\"b\":30}",
            "{\"p\":2,\"i\":0,\"a\":64,\"b\":30},{\"p\":0,\"i\":0,\"a\":30,\"b\":64}"
        ),
        replaced(frozen, "\"a\":30", "\"a\":0"),
        replaced(frozen, "\"b\":20", "\"b\":-4"),
        replaced(frozen, "\"a\":30,", "\"a\":30,\"extra\":1,"),
        replaced(frozen, "\"splitters\"", "\"splitter\""),
        frozen + "x",
        "",
    };
    for (const std::string &text : rejected) {
        EXPECT_FALSE(IRPrefab::Layout::deserialize(text)) << text;
        IRPrefab::Layout::compute();
        EXPECT_EQ(IRPrefab::Layout::serialize(), before) << text;
    }
}

// The parser reads every number as a double; restore still takes only bare
// digit tokens, as `serialize` writes them. Each rejected string would change
// the layout if accepted, which the integer control proves.
TEST_F(LuaLayoutBindings, RestoreRejectsNonDigitNumberTokens) {
    run(kFourLeafLayoutScript);
    IRPrefab::Layout::compute();
    const std::string before = IRPrefab::Layout::serialize();
    const std::string frozen = kFrozenFourLeafLayout;
    const std::string_view sizes = "\"a\":38,\"b\":20";

    const std::string rejected[] = {
        replaced(frozen, sizes, "\"a\":30.0,\"b\":28"),
        replaced(frozen, sizes, "\"a\":3e1,\"b\":28"),
        replaced(frozen, sizes, "\"a\":30,\"b\":28.0"),
        replaced(replaced(frozen, sizes, "\"a\":30,\"b\":28"), "\"v\":1", "\"v\":1.0"),
        replaced(replaced(frozen, sizes, "\"a\":30,\"b\":28"), "\"i\":0", "\"i\":-0"),
    };
    for (const std::string &text : rejected) {
        EXPECT_FALSE(IRPrefab::Layout::deserialize(text)) << text;
        IRPrefab::Layout::compute();
        EXPECT_EQ(IRPrefab::Layout::serialize(), before) << text;
    }

    ASSERT_TRUE(IRPrefab::Layout::deserialize(replaced(frozen, sizes, "\"a\":30,\"b\":28")));
    IRPrefab::Layout::compute();
    EXPECT_NE(IRPrefab::Layout::serialize(), before);
}

// Member order inside an object is not part of the contract.
TEST_F(LuaLayoutBindings, RestoreAcceptsAnyMemberOrder) {
    run(kFourLeafLayoutScript);
    IRPrefab::Layout::compute();
    const std::string before = IRPrefab::Layout::serialize();
    const std::string reordered =
        R"json({"splitters":[{"b":64,"a":30,"i":0,"p":0},{"p":2,"i":0,"a":64,"b":30},)json"
        R"json({"p":3,"i":0,"a":38,"b":20}],"v":1})json";
    ASSERT_TRUE(IRPrefab::Layout::deserialize(reordered));
    IRPrefab::Layout::compute();
    EXPECT_EQ(IRPrefab::Layout::serialize(), before);
}

} // namespace
