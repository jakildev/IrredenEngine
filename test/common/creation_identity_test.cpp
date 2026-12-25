#include <gtest/gtest.h>

#include <irreden/common/identity.hpp>
#include <irreden/entity/entity_manager.hpp>

#include "scoped_temp_dir.hpp"

namespace {

class CreationIdentityTest : public testing::Test {
  protected:
    IREntity::EntityManager m_entityManager;
    IRTest::ScopedTempDir m_temp{"creation-identity"};
};

TEST_F(CreationIdentityTest, ResolvesTargetByExecutableStem) {
    const auto manifest = m_temp.write(
        "creation.json",
        R"json({
          "version": 1,
          "name": "Creation fallback",
          "description": "Creation description",
          "tier": "example",
          "source": [{"path": "creation.cpp", "note": "Fallback source"}],
          "targets": [{"name": "IRFirst", "display": "First"},
                      {"name": "IRSecond", "display": "Second"}]
        })json"
    );

    ASSERT_TRUE(IRPrefab::Identity::load(manifest, "IRSecond"));
    EXPECT_TRUE(IRPrefab::Identity::loaded());
    EXPECT_EQ(IRPrefab::Identity::title(), "Second");
    EXPECT_EQ(IRPrefab::Identity::description(), "Creation description");
    EXPECT_EQ(IRPrefab::Identity::tier(), IRAsset::CreationTier::EXAMPLE);
    ASSERT_EQ(IRPrefab::Identity::sources().size(), 1u);
    EXPECT_EQ(IRPrefab::Identity::sources()[0].path_, "creation.cpp");
}

TEST_F(CreationIdentityTest, TargetOverridesReplaceCreationMetadata) {
    const auto manifest = m_temp.write(
        "creation.json",
        R"json({
          "version": 1,
          "name": "Creation fallback",
          "description": "Creation description",
          "tier": "example",
          "source": [{"path": "creation.cpp", "note": "Fallback source"}],
          "targets": [{
            "name": "IRProbe",
            "display": "Target title",
            "description": "Target description",
            "tier": "fixture",
            "source": [{"path": "target.cpp", "note": "Target source"}]
          }]
        })json"
    );

    ASSERT_TRUE(IRPrefab::Identity::load(manifest, "IRProbe"));
    EXPECT_EQ(IRPrefab::Identity::title(), "Target title");
    EXPECT_EQ(IRPrefab::Identity::description(), "Target description");
    EXPECT_EQ(IRPrefab::Identity::tier(), IRAsset::CreationTier::FIXTURE);
    ASSERT_EQ(IRPrefab::Identity::sources().size(), 1u);
    EXPECT_EQ(IRPrefab::Identity::sources()[0].path_, "target.cpp");
}

TEST_F(CreationIdentityTest, MissingManifestLeavesIdentityUnloaded) {
    EXPECT_FALSE(IRPrefab::Identity::load(m_temp / "missing.json", "IRProbe"));
    EXPECT_FALSE(IRPrefab::Identity::loaded());
    EXPECT_TRUE(IRPrefab::Identity::title().empty());
    EXPECT_TRUE(IRPrefab::Identity::sources().empty());
}

} // namespace
