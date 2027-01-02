// Every `tagGpuStage(<system>, "<name>")` literal under engine/ must name a
// row of `gpuStageRegistry()`. An unknown name is a logged no-op at startup,
// so a tag and the registry can drift apart with nothing failing.

#include <gtest/gtest.h>

#include "test_paths.hpp"

#include <irreden/render/gpu_stage_timing.hpp>
#include <irreden/utility/file_utils.hpp>

#include <filesystem>
#include <optional>
#include <regex>
#include <set>
#include <string>

namespace {

bool isSourceFile(const std::filesystem::path &path) {
    const std::string ext = path.extension().string();
    return ext == ".hpp" || ext == ".cpp" || ext == ".h" || ext == ".mm";
}

// Name literals passed as the last argument of a `tagGpuStage(...)` call. The
// pattern forbids `;` and `"` before the literal, so the helper's own
// declaration and a name held in a variable are not read.
std::set<std::string> taggedStageNames() {
    const std::regex call(R"re(tagGpuStage\(\s*[^;"]*,\s*"(\w+)"\s*\))re");
    std::set<std::string> names;
    for (const auto &entry : std::filesystem::recursive_directory_iterator(IR_TEST_ENGINE_DIR)) {
        if (!entry.is_regular_file() || !isSourceFile(entry.path())) {
            continue;
        }
        const std::optional<std::string> text = IRUtility::readFile(entry.path());
        if (!text) {
            ADD_FAILURE() << "cannot read " << entry.path().string();
            continue;
        }
        for (std::sregex_iterator it(text->begin(), text->end(), call), end; it != end; ++it) {
            names.insert((*it)[1].str());
        }
    }
    return names;
}

} // namespace

TEST(GpuStageRegistry, EveryTaggedStageNameHasARegistryRow) {
    std::set<std::string> registered;
    for (const auto &info : IRRender::gpuStageRegistry()) {
        registered.insert(std::string{info.name_});
    }
    EXPECT_EQ(registered.size(), IRRender::kGpuStageCount) << "duplicate registry name";

    const std::set<std::string> tagged = taggedStageNames();
    // Non-vacuity: a scan that finds nothing would pass for any registry.
    ASSERT_GE(tagged.size(), 10u) << "tagGpuStage scan found too few call sites";
    EXPECT_TRUE(tagged.contains("fbToScreen"));
    for (const std::string &name : tagged) {
        EXPECT_TRUE(registered.contains(name))
            << "tagGpuStage(\"" << name << "\") has no gpuStageRegistry() row";
    }
}
