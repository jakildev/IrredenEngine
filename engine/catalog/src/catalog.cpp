#include <irreden/ir_catalog.hpp>

#include <irreden/asset/json_reader.hpp>
#include <irreden/ir_platform.hpp>
#include <irreden/utility/path_utils.hpp>

#include "catalog_detail.hpp"

#include <algorithm>
#include <filesystem>
#include <map>
#include <memory>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#endif

namespace IRCatalog {
namespace {

std::string executableKey(const std::filesystem::path &path) {
    std::string name = path.filename().string();
    if (name.size() >= 4 && detail::lowerAscii(name.substr(name.size() - 4)) == ".exe") {
        name.resize(name.size() - 4);
    }
    return IRPlatform::kIsWindows ? detail::lowerAscii(std::move(name)) : name;
}

using Executables = std::map<std::string, std::filesystem::path>;

void recordExecutable(Executables &executables, const std::filesystem::path &path) {
    const auto key = executableKey(path);
    if (key.empty())
        return;
    const auto [found, inserted] = executables.try_emplace(key, path);
    if (!inserted && path < found->second)
        found->second = path;
}

#ifdef _WIN32
// The directory search already supplies type and reparse attributes. Asking
// MinGW for each entry's status again dominates startup on large build trees.
void collectExecutables(const std::filesystem::path &directory, int depth, Executables &result) {
    WIN32_FIND_DATAW entry{};
    const HANDLE search = FindFirstFileW((directory / L"*").c_str(), &entry);
    if (search == INVALID_HANDLE_VALUE)
        return;
    const auto closeSearch = [](void *handle) { FindClose(handle); };
    const std::unique_ptr<void, decltype(closeSearch)> guard(search, closeSearch);
    do {
        const std::wstring_view name(entry.cFileName);
        if (name == L"." || name == L".." ||
            (entry.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT))
            continue;
        if (entry.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) {
            if (depth < 7)
                collectExecutables(directory / name, depth + 1, result);
        } else if (name.size() > 4 && _wcsicmp(entry.cFileName + name.size() - 4, L".exe") == 0) {
            recordExecutable(result, directory / name);
        }
    } while (FindNextFileW(search, &entry));
}
#else
bool isExecutable(const std::filesystem::directory_entry &entry, std::error_code &error) {
    const auto permissions = entry.status(error).permissions();
    if (error) {
        return false;
    }
    using std::filesystem::perms;
    return (permissions & (perms::owner_exec | perms::group_exec | perms::others_exec)) !=
           perms::none;
}

#endif

Executables findExecutables(const std::filesystem::path &buildDir) {
    Executables executables;
#ifdef _WIN32
    if (!buildDir.empty())
        collectExecutables(buildDir, 0, executables);
#else
    std::error_code error;
    std::filesystem::recursive_directory_iterator iterator(
        buildDir,
        std::filesystem::directory_options::skip_permission_denied,
        error
    );
    const std::filesystem::recursive_directory_iterator end;
    while (!error && iterator != end) {
        const auto &entry = *iterator;
        if (entry.is_directory(error) && iterator.depth() >= 7) {
            iterator.disable_recursion_pending();
        } else if (
            !entry.is_symlink(error) && entry.is_regular_file(error) && isExecutable(entry, error)
        ) {
            recordExecutable(executables, entry.path());
        }
        iterator.increment(error);
    }
#endif
    return executables;
}

bool isBuildInput(const std::filesystem::path &path) {
    const auto extension = path.extension();
    return path.filename() == "CMakeLists.txt" || extension == ".cmake" || extension == ".c" ||
           extension == ".cc" || extension == ".cpp" || extension == ".cxx" || extension == ".h" ||
           extension == ".hh" || extension == ".hpp" || extension == ".hxx" ||
           extension == ".inl" || extension == ".ipp" || extension == ".tpp" || extension == ".m" ||
           extension == ".mm";
}

double newestBuildInput(const std::filesystem::path &directory, bool recursive) {
    double newest = 0.0;
    std::error_code error;
    std::filesystem::recursive_directory_iterator iterator(
        directory,
        std::filesystem::directory_options::skip_permission_denied,
        error
    );
    const std::filesystem::recursive_directory_iterator end;
    while (!error && iterator != end) {
        const auto &path = iterator->path();
        const auto status = iterator->symlink_status(error);
        if (std::filesystem::is_directory(status)) {
            if (!recursive || detail::skipDirectory(path) || path.filename() == "test" ||
                path.filename() == "save_files")
                iterator.disable_recursion_pending();
        } else if (std::filesystem::is_regular_file(status) && isBuildInput(path)) {
            if (const double modified = detail::modifiedTime(path); modified > newest)
                newest = modified;
        }
        iterator.increment(error);
    }
    return newest;
}

bool hasNewerStagedScript(
    const std::filesystem::path &sourceDir, const std::filesystem::path &stagedDir
) {
    std::error_code error;
    if (!std::filesystem::is_directory(std::filesystem::symlink_status(sourceDir, error)) ||
        !std::filesystem::is_directory(std::filesystem::symlink_status(stagedDir, error))) {
        return false;
    }
    const std::filesystem::directory_iterator scripts(
        sourceDir,
        std::filesystem::directory_options::skip_permission_denied,
        error
    );
    for (auto iterator = scripts; !error && iterator != std::filesystem::directory_iterator{};
         iterator.increment(error)) {
        const auto &source = iterator->path();
        if (source.extension() != ".lua" ||
            !std::filesystem::is_regular_file(iterator->symlink_status(error))) {
            continue;
        }
        const auto staged = stagedDir / source.filename();
        std::error_code stagedError;
        if (!std::filesystem::is_regular_file(
                std::filesystem::symlink_status(staged, stagedError)
            ) ||
            detail::modifiedTime(source) <= detail::modifiedTime(staged)) {
            continue;
        }
        const auto original = detail::readText(source);
        const auto copy = detail::readText(staged);
        if (original && copy && *original != *copy)
            return true;
    }
    return false;
}

struct PackageArchive {
    std::string filename_;
    std::filesystem::path path_;
    std::filesystem::file_time_type modified_;
};

// Regular files directly under @p buildDir ending in `.zip`; symlinks are skipped.
std::vector<PackageArchive> findArchives(const std::filesystem::path &buildDir) {
    std::vector<PackageArchive> archives;
    std::error_code error;
    std::filesystem::directory_iterator iterator(
        buildDir,
        std::filesystem::directory_options::skip_permission_denied,
        error
    );
    const std::filesystem::directory_iterator end;
    while (!error && iterator != end) {
        const auto &entry = *iterator;
        std::string filename = entry.path().filename().string();
        std::error_code entryError;
        if (filename.ends_with(".zip") && !entry.is_symlink(entryError) &&
            entry.is_regular_file(entryError)) {
            const auto modified = entry.last_write_time(entryError);
            if (!entryError) {
                archives.push_back({std::move(filename), entry.path(), modified});
            }
        }
        iterator.increment(error);
    }
    return archives;
}

// `<target>-<os>-<arch>.zip`, the name irreden_package_target writes: exactly one
// `-` between two non-empty parts after the prefix, so `IRFoo` never claims the
// archive of a target named `IRFoo-bar`.
bool isPackageArchiveOf(std::string_view filename, std::string_view target) {
    constexpr std::string_view kExtension = ".zip";
    if (filename.size() <= target.size() + 1 + kExtension.size() || !filename.starts_with(target) ||
        filename[target.size()] != '-') {
        return false;
    }
    const std::string_view tag =
        filename.substr(target.size() + 1, filename.size() - target.size() - 1 - kExtension.size());
    const std::size_t dash = tag.find('-');
    return dash != std::string_view::npos && dash > 0 && dash + 1 < tag.size() &&
           tag.find('-', dash + 1) == std::string_view::npos;
}

// The newest archive of @p target; equal times resolve to the lexically first name.
const PackageArchive *
newestPackageArchive(const std::vector<PackageArchive> &archives, std::string_view target) {
    const PackageArchive *newest = nullptr;
    for (const auto &archive : archives) {
        if (!isPackageArchiveOf(archive.filename_, target)) {
            continue;
        }
        if (newest == nullptr || archive.modified_ > newest->modified_ ||
            (archive.modified_ == newest->modified_ && archive.filename_ < newest->filename_)) {
            newest = &archive;
        }
    }
    return newest;
}

std::optional<std::int64_t>
optionalInteger(const IRAsset::JsonValue &object, std::string_view key) {
    const auto *value = object.find(key);
    if (value == nullptr || value->isNull()) {
        return std::nullopt;
    }
    return value->asInt();
}

std::optional<RunVerdict> readVerdict(const std::filesystem::path &path) {
    const auto text = detail::readText(path);
    if (!text) {
        return std::nullopt;
    }
    const auto parsed = IRAsset::parseJson(*text);
    if (!parsed || !parsed->isObject()) {
        return std::nullopt;
    }

    const auto *verdict = parsed->find("verdict");
    const auto *exe = parsed->find("exe");
    const auto *argv = parsed->find("argv");
    const auto *at = parsed->find("at");
    if (verdict == nullptr || verdict->asString() == nullptr || exe == nullptr ||
        exe->asString() == nullptr || argv == nullptr || argv->asArray() == nullptr ||
        at == nullptr || at->asString() == nullptr) {
        return std::nullopt;
    }

    RunVerdict result;
    result.verdict_ = *verdict->asString();
    result.exe_ = *exe->asString();
    result.exit_ = optionalInteger(*parsed, "exit");
    result.signal_ = optionalInteger(*parsed, "signal");
    result.at_ = *at->asString();
    for (const auto &argument : *argv->asArray()) {
        if (const auto *string = argument.asString()) {
            result.argv_.push_back(*string);
        } else {
            return std::nullopt;
        }
    }
    return result;
}

std::vector<std::filesystem::path> creationCandidates(const std::filesystem::path &root) {
    std::vector<std::filesystem::path> candidates;
    const auto creations = root / "creations";
    std::error_code error;
    std::filesystem::recursive_directory_iterator iterator(
        creations,
        std::filesystem::directory_options::skip_permission_denied,
        error
    );
    const std::filesystem::recursive_directory_iterator end;
    while (!error && iterator != end) {
        const auto &entry = *iterator;
        if (entry.is_symlink(error)) {
            if (entry.is_directory(error)) {
                iterator.disable_recursion_pending();
            }
            iterator.increment(error);
            continue;
        }
        if (entry.is_directory(error)) {
            if (detail::skipDirectory(entry.path()) || iterator.depth() >= 3) {
                iterator.disable_recursion_pending();
            }
        } else if (
            entry.is_regular_file(error) && (entry.path().filename() == "creation.json" ||
                                             entry.path().filename() == "CMakeLists.txt")
        ) {
            const auto directory = entry.path().parent_path();
            if (directory != creations) {
                candidates.push_back(directory);
            }
        }
        iterator.increment(error);
    }
    std::sort(candidates.begin(), candidates.end());
    candidates.erase(std::unique(candidates.begin(), candidates.end()), candidates.end());
    return candidates;
}

IRAsset::ManifestError unreadableManifestError() {
    IRAsset::ManifestError error;
    error.message_ = "could not read creation.json";
    return error;
}

IRAsset::ManifestError containedManifestPathError(std::string path) {
    IRAsset::ManifestError error;
    error.path_ = std::move(path);
    error.message_ = "path must stay under its catalog root";
    return error;
}

// Docs and shared links resolve inside @p docsBase, the checkout the
// manifest belongs to; every returned path is relative to @p toolRoot. A
// missing link is the inventory's concern, not the manifest's.
std::optional<IRAsset::ManifestError> resolveManifestPaths(
    IRAsset::CreationManifest &manifest,
    const std::filesystem::path &creationDirectory,
    const std::filesystem::path &docsBase,
    const std::filesystem::path &toolRoot
) {
    if (!manifest.thumbnail_.empty()) {
        const auto thumbnail =
            IRUtility::resolveContainedPath(creationDirectory, manifest.thumbnail_);
        if (!thumbnail) {
            return containedManifestPathError("thumbnail");
        }
        manifest.thumbnail_ = detail::relativeString(*thumbnail, toolRoot);
    }

    const auto resolveAll = [&](std::string_view key, std::vector<std::string> &paths) {
        for (std::size_t index = 0; index < paths.size(); ++index) {
            const auto resolved = IRUtility::resolveContainedPath(docsBase, paths[index]);
            if (!resolved) {
                return std::optional{
                    containedManifestPathError(std::string(key) + "[" + std::to_string(index) + "]")
                };
            }
            paths[index] = detail::relativeString(*resolved, toolRoot);
        }
        return std::optional<IRAsset::ManifestError>{};
    };
    if (auto error = resolveAll("docs", manifest.docs_)) {
        return error;
    }
    return resolveAll("shared", manifest.shared_);
}

} // namespace

CatalogService::CatalogService(std::filesystem::path toolRoot) {
    if (toolRoot.empty()) {
        throw std::invalid_argument("catalog requires a tool root");
    }
    std::error_code error;
    m_toolRoot = std::filesystem::weakly_canonical(toolRoot, error);
    if (error || !std::filesystem::is_directory(m_toolRoot, error) || error) {
        throw std::invalid_argument("catalog tool root must be an existing directory");
    }
}

std::filesystem::path
CatalogService::resolve(std::string_view relative, std::string_view field) const {
    const auto resolved = IRUtility::resolveContainedPath(m_toolRoot, relative);
    if (!resolved) {
        throw std::invalid_argument(
            "catalog " + std::string(field) + " must stay under the tool root"
        );
    }
    return *resolved;
}

Catalog CatalogService::scan(std::string_view root, std::string_view buildDir) const {
    const auto resolvedRoot = resolve(root, "root");
    Catalog catalog;
    scanTree(
        catalog,
        resolvedRoot,
        resolve(buildDir, "buildDir"),
        detail::relativeString(resolvedRoot, m_toolRoot),
        m_toolRoot
    );
    return catalog;
}

std::vector<std::string> CatalogService::roots() const {
    return IRUtility::discoverWorktreeRoots(m_toolRoot);
}

Catalog CatalogService::scanRoots(std::span<const std::string> roots) const {
    std::vector<std::string> ids(roots.begin(), roots.end());
    for (const auto &id : ids) {
        if (!IRUtility::isWorktreeRootId(id)) {
            throw std::invalid_argument("catalog root '" + id + "' is not a worktree root id");
        }
    }
    std::sort(ids.begin(), ids.end());
    ids.erase(std::unique(ids.begin(), ids.end()), ids.end());

    Catalog catalog;
    for (const auto &id : ids) {
        // A root that vanished, or never was a live worktree, contributes nothing.
        if (const auto resolvedRoot = IRUtility::resolveWorktreeRoot(m_toolRoot, id)) {
            // A `build` that resolves outside its root reads as no build tree:
            // an empty path names no executable and no archive.
            const auto buildDir = IRUtility::resolveContainedPath(*resolvedRoot, "build");
            scanTree(
                catalog,
                *resolvedRoot,
                buildDir.value_or(std::filesystem::path{}),
                id,
                *resolvedRoot
            );
        }
    }
    return catalog;
}

void CatalogService::scanTree(
    Catalog &catalog,
    const std::filesystem::path &resolvedRoot,
    const std::filesystem::path &resolvedBuildDir,
    const std::string &rootId,
    const std::filesystem::path &docsBase
) const {
    const auto executables = findExecutables(resolvedBuildDir);
    const auto archives = findArchives(resolvedBuildDir);
    double sharedInputTime = 0.0;
    if (!executables.empty()) {
        const double sharedInputs[] = {
            detail::modifiedTime(resolvedRoot / "CMakeLists.txt"),
            newestBuildInput(resolvedRoot / "engine", true),
            newestBuildInput(resolvedRoot / "cmake", true),
        };
        sharedInputTime = *std::ranges::max_element(sharedInputs);
    }
    std::map<std::pair<std::filesystem::path, bool>, double> sourceTimes;
    const auto sourceTime = [&sourceTimes](const std::filesystem::path &path, bool recursive) {
        const auto [time, inserted] = sourceTimes.try_emplace({path, recursive});
        if (inserted)
            time->second = newestBuildInput(path, recursive);
        return time->second;
    };

    for (const auto &directory : creationCandidates(resolvedRoot)) {
        Creation creation;
        creation.root_ = rootId;
        creation.dir_ = detail::relativeString(directory, m_toolRoot);

        const auto manifestPath = directory / "creation.json";
        std::error_code error;
        if (!std::filesystem::is_regular_file(manifestPath, error) || error) {
            catalog.creations_.push_back(std::move(creation));
            continue;
        }

        const auto text = detail::readText(manifestPath);
        if (!text) {
            creation.error_ = unreadableManifestError();
            catalog.creations_.push_back(std::move(creation));
            continue;
        }
        auto manifest = IRAsset::parseCreationManifest(*text);
        if (!manifest) {
            creation.error_ = std::move(manifest.error());
            catalog.creations_.push_back(std::move(creation));
            continue;
        }

        if (auto pathError = resolveManifestPaths(*manifest, directory, docsBase, m_toolRoot)) {
            creation.error_ = std::move(*pathError);
            catalog.creations_.push_back(std::move(creation));
            continue;
        }

        creation.manifest_ = std::move(*manifest);
        for (const auto &target : creation.manifest_->targets_) {
            TargetState state;
            state.name_ = target.name_;
            state.display_ = target.display_;
            const std::string key =
                IRPlatform::kIsWindows ? detail::lowerAscii(target.name_) : target.name_;
            const auto executable = executables.find(key);
            if (executable != executables.end()) {
                state.built_ = true;
                state.exePath_ = detail::relativeString(executable->second, m_toolRoot);
                state.mtime_ = detail::modifiedTime(executable->second);
                const auto outputDir =
                    executable->second.parent_path().lexically_relative(resolvedBuildDir);
                const auto sourceDir =
                    IRUtility::resolveContainedPath(resolvedRoot, outputDir.generic_string());
                state.rebuildSuggested_ =
                    state.mtime_ != 0.0 &&
                    (sharedInputTime > state.mtime_ || sourceTime(directory, false) > state.mtime_);
                if (!state.rebuildSuggested_ && sourceDir) {
                    const auto relative = sourceDir->lexically_relative(directory);
                    if (!relative.empty() && *relative.begin() != "..") {
                        const auto stagedScripts = executable->second.parent_path() / "scripts";
                        state.rebuildSuggested_ =
                            (state.mtime_ != 0.0 && sourceTime(*sourceDir, true) > state.mtime_) ||
                            hasNewerStagedScript(*sourceDir, stagedScripts) ||
                            hasNewerStagedScript(*sourceDir / "scripts", stagedScripts);
                    }
                }
                state.launchDescriptor_ = readLaunchDescriptor(
                    executable->second.parent_path() / (target.name_ + ".irargs.json"),
                    state.mtime_
                );
                const auto resultPath = resolvedBuildDir / "ir-run-results" /
                                        (executable->second.filename().string() + ".last.json");
                state.lastRun_ = readVerdict(resultPath);
                if (!state.lastRun_) {
                    state.lastRun_ = readVerdict(
                        resolvedBuildDir / "ir-run-results" / (target.name_ + ".last.json")
                    );
                }
            }
            if (target.package_) {
                if (const auto *archive = newestPackageArchive(archives, target.name_)) {
                    state.packagePath_ = detail::relativeString(archive->path_, m_toolRoot);
                }
            }
            creation.targets_.push_back(std::move(state));
        }
        catalog.creations_.push_back(std::move(creation));
    }
}

} // namespace IRCatalog
