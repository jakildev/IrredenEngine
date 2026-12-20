#ifndef IR_TEST_FOG_SAVE_ROOT_H
#define IR_TEST_FOG_SAVE_ROOT_H

// PURPOSE: A fresh fog persistence root under the temp directory, removed on
//   scope exit, for tests that save a world field and reopen it.

#include <irreden/render/fog_world_field.hpp>
#include <irreden/world/field_chunk_persistence.hpp>

#include "scoped_temp_dir.hpp"

#include <filesystem>
#include <string>

namespace IRTest {

class ScopedFogSaveRoot {
  public:
    ScopedFogSaveRoot()
        : m_dir("fog-save-root") {}

    /// Fog-layer persistence rooted at @p subdirectory of this root.
    IRWorld::FieldChunkDiskPersistence store(const std::string &subdirectory = "") const {
        return *IRPrefab::Fog::createFieldPersistence((m_dir.path() / subdirectory).string());
    }

    const std::filesystem::path &path() const {
        return m_dir.path();
    }

  private:
    ScopedTempDir m_dir;
};

} // namespace IRTest

#endif /* IR_TEST_FOG_SAVE_ROOT_H */
