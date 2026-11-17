#include <irreden/render/shader.hpp>
#include <irreden/render/metal/metal_runtime.hpp>
#include <irreden/ir_profile.hpp>
#include <irreden/ir_utility.hpp>

#include <cstdint>
#include <filesystem>
#include <functional>
#include <stdexcept>
#include <string>
#include <unordered_map>
#include <unordered_set>

namespace IRRender {

namespace {

std::string metalShaderFileForStage(const ShaderStage &stage) {
    const std::filesystem::path glslPath(stage.getFilepath());
    std::string filename = glslPath.filename().string();
    if (stage.getType() == ShaderType::VERTEX || stage.getType() == ShaderType::FRAGMENT) {
        if (filename.size() > 2) {
            filename = filename.substr(2);
        }
    }
    const std::filesystem::path metalPath =
        glslPath.parent_path() / "metal" / std::filesystem::path(filename).replace_extension(".metal");
    return metalPath.string();
}

std::string metalFunctionNameForStage(const ShaderStage &stage) {
    return std::filesystem::path(stage.getFilepath()).stem().string();
}

MTL::Size threadgroupSizeForFunctionName(const std::string &functionName) {
    if (functionName == "c_peraxis_hover_resolve" || functionName == "c_presented_pick_clear") {
        return MTL::Size(64, 1, 1);
    }
    // One thread per overflow record, on the overflow relight's 64-wide grid.
    if (functionName == "c_per_axis_overflow_census") {
        return MTL::Size(64, 1, 1);
    }
    // One thread per 32-pixel block of the occluder prepass.
    if (functionName == "c_per_axis_occluder_reduce") {
        return MTL::Size(1, 1, 1);
    }
    // One thread per per-axis list entry; must match Metal's
    // kPerAxisEntriesPerGroup, which perAxisDispatchEntry shares with the
    // compact writer.
    if (functionName == "c_voxel_to_trixel_stage_1_per_axis" ||
        functionName == "c_voxel_to_trixel_stage_1_per_axis_winner_resolve" ||
        functionName == "c_voxel_to_trixel_stage_1_overflow_append" ||
        functionName == "c_voxel_to_trixel_stage_2_per_axis") {
        return MTL::Size(64, 1, 1);
    }
    if (functionName == "c_voxel_to_trixel_stage_1" ||
        functionName == "c_voxel_to_trixel_stage_1_feeder" ||
        functionName == "c_voxel_to_trixel_stage_1_winner_resolve" ||
        functionName == "c_voxel_to_trixel_stage_2" ||
        functionName == "c_voxel_to_trixel_stage_2_winner") {
        // Must match Metal's kStageMicroSlicesPerGroup;
        // voxelDispatchLane shares this packing with the compact writer.
        return MTL::Size(2, 3, 32);
    }
    if (functionName == "c_text_to_trixel") {
        return MTL::Size(6, 11, 1);
    }
    // kCanvasImageGroupSize texels on each side.
    if (functionName == "c_canvas_image_to_trixel") {
        return MTL::Size(8, 8, 1);
    }
    if (functionName == "c_shapes_to_trixel_depth" ||
        functionName == "c_shapes_to_trixel_publish" ||
        functionName == "c_shapes_to_trixel_caster" ||
        functionName == "c_shapes_to_trixel_owner") {
        return MTL::Size(8, 8, 1);
    }
    if (functionName == "c_voxel_visibility_compact" ||
        functionName == "c_voxel_visibility_compact_ceiling" ||
        functionName == "c_update_voxel_positions" ||
        functionName == "c_revoxelize_detached" ||
        functionName == "c_update_gpu_particles" ||
        functionName == "c_render_gpu_particles_to_trixel" ||
        functionName == "c_render_stateless_particles_to_trixel" ||
        functionName == "c_light_overflow_faces" ||
        functionName == "c_fog_overflow_faces" ||
        functionName == "c_bake_voxel_sun_faces") {
        return MTL::Size(64, 1, 1);
    }
    if (functionName == "c_build_sun_hierarchy") {
        return MTL::Size(128, 1, 1);
    }
    // Overflow canonical sort uses 256 threads over a 2048-element fused slab
    // (8 elements/thread). MUST match the GLSL local_size_x literal and
    // the kSortThreads constant in both kernels.
    if (functionName == "c_per_axis_overflow_sort") {
        return MTL::Size(256, 1, 1);
    }
    if (functionName == "c_trixel_to_trixel") {
        return MTL::Size(16, 16, 1);
    }
    if (functionName == "c_lighting_to_trixel" || functionName == "c_lighting_to_trixel_shapes" ||
        functionName == "c_lighting_to_trixel_glitch_source" ||
        functionName == "c_lighting_to_trixel_shapes_glitch_source") {
        return MTL::Size(16, 16, 1);
    }
    if (functionName == "c_compute_voxel_ao" ||
        functionName == "c_compute_voxel_ao_shapes" ||
        functionName == "c_compute_voxel_ao_smooth_yaw" ||
        functionName == "c_compute_voxel_ao_shapes_smooth_yaw") {
        return MTL::Size(16, 16, 1);
    }
    if (functionName == "c_fog_to_trixel" || functionName == "c_fog_to_trixel_surface" ||
        functionName == "c_trixel_glitch" ||
        functionName == "c_trixel_glitch_per_axis" ||
        functionName == "c_trixel_glitch_per_axis_mark" ||
        functionName == "c_trixel_glitch_per_axis_writeback") {
        return MTL::Size(16, 16, 1);
    }
    if (functionName == "c_build_distance_hiz") {
        return MTL::Size(16, 16, 1);
    }
    if (functionName == "c_chunk_occlusion_cull") {
        return MTL::Size(64, 1, 1);
    }
    if (functionName == "c_compute_sun_shadow" ||
        functionName == "c_compute_sun_shadow_shapes" ||
        functionName == "c_compute_sun_shadow_surface" ||
        functionName == "c_compute_sun_shadow_shapes_surface") {
        return MTL::Size(16, 16, 1);
    }
    if (functionName == "c_bake_box_sun_shadow") {
        return MTL::Size(64, 1, 1);
    }
    if (functionName == "c_bake_sun_shadow_map" ||
        functionName == "c_bake_sun_shadow_map_second_depth" ||
        functionName == "c_clear_sun_shadow_map") {
        return MTL::Size(16, 16, 1);
    }
    // The cooperative bake reduces an 8x8 pixel tile's splat boxes in one
    // threadgroup window (IR_SUN_BAKE_GROUP_SIZE in its wrapper).
    if (functionName == "c_bake_sun_shadow_map_cooperative") {
        return MTL::Size(8, 8, 1);
    }
    if (functionName == "c_resolve_per_axis_screen_depth" ||
        functionName == "c_resolve_per_axis_blit" ||
        functionName == "c_resolve_world_placed_depth") {
        return MTL::Size(16, 16, 1);
    }
    // Per-axis empty-cell compaction uses one thread per canvas cell, dispatched
    // 2D over the axis grid (matches local_size_{x,y} = 16 in
    // c_per_axis_cell_compact.glsl). Reads the distance image via imageLoad —
    // no image-atomic scratch, so it is NOT in functionUsesImageAtomicScratch.
    if (functionName == "c_per_axis_cell_compact") {
        return MTL::Size(16, 16, 1);
    }
    // The per-axis store reset walks the occupied-cell list in
    // kPerAxisCellComputeTile (16 x 16) groups, like every other list consumer.
    if (functionName == "c_per_axis_cell_clear") {
        return MTL::Size(16, 16, 1);
    }
    if (functionName == "c_clear_light_volume") {
        return MTL::Size(8, 8, 8);
    }
    if (functionName == "c_seed_light_volume") {
        return MTL::Size(64, 1, 1);
    }
    if (functionName == "c_propagate_light_volume") {
        return MTL::Size(8, 8, 4);
    }
    // Per-axis dispatch-dimension finalization uses one thread per axis,
    // dispatched as (kAxisCount, 1, 1). This is an explicit entry rather than
    // an implicit coincidence with the fallback below.
    if (functionName == "c_per_axis_cell_finalize") {
        return MTL::Size(1, 1, 1);
    }
    return MTL::Size(1, 1, 1);
}

// Kernels that declare the R32I image-atomic scratch buffer at
// kMetalImageAtomicScratchSlot (16). bindComputeResources binds the sticky
// per-frame scratch ONLY for these — slot 16 doubles as
// kBufferIndex_RevoxelizeDetachedParams for c_revoxelize_detached (the Metal
// 0-30 table has no free index), and an unconditional bind clobbered that
// params UBO on every encode after the first distance-image bind. The fill then
// reads distance-clear words as its params and authors nothing. Like
// threadgroupSizeForFunctionName above — whose membership is enforced by
// cmake/run_metal_kernel_registry_check.cmake — this list is
// hand-maintained but not un-checked:
// cmake/run_metal_scratch_consumer_check.cmake derives the expected
// set from the kernels' own sources (an atomic parameter at
// kMetalImageAtomicScratchSlot, reached through the wrapper → *_body.metal
// include chain) and fails the same CI workflow and targets on drift in
// either direction: a consumer missing here, or a name here that declares no
// such parameter, since the bind would then land on
// whatever it does declare.
bool functionUsesImageAtomicScratch(const std::string &functionName) {
    return functionName == "c_per_axis_cell_clear" ||
           functionName == "c_voxel_to_trixel_stage_1" ||
           functionName == "c_voxel_to_trixel_stage_1_feeder" ||
           functionName == "c_voxel_to_trixel_stage_1_winner_resolve" ||
           functionName == "c_voxel_to_trixel_stage_1_per_axis" ||
           functionName == "c_voxel_to_trixel_stage_1_per_axis_winner_resolve" ||
           functionName == "c_voxel_to_trixel_stage_1_overflow_append" ||
           functionName == "c_voxel_to_trixel_stage_2" ||
           functionName == "c_voxel_to_trixel_stage_2_winner" ||
           functionName == "c_voxel_to_trixel_stage_2_per_axis" ||
           functionName == "c_shapes_to_trixel_depth" ||
           functionName == "c_shapes_to_trixel_publish" ||
           functionName == "c_shapes_to_trixel_caster" ||
           functionName == "c_shapes_to_trixel_owner" ||
           functionName == "c_render_gpu_particles_to_trixel" ||
           functionName == "c_render_stateless_particles_to_trixel";
}

// Minimal #include "name.metal" preprocessor.  Resolves header references
// against the directory of the file currently being parsed and prevents
// infinite recursion via a visited set.  We need this because Metal's
// newLibraryWithSource: API does not perform user-include resolution.
std::string loadAndPreprocessMetalSource(
    const std::string &filepath,
    std::unordered_set<std::string> &visited
) {
    const std::string canonical = std::filesystem::weakly_canonical(filepath).string();
    if (visited.count(canonical) != 0) {
        return std::string{};
    }
    visited.insert(canonical);

    const std::string source = IRUtility::readFileAsString(filepath);
    const std::filesystem::path baseDir =
        std::filesystem::path(filepath).parent_path();

    std::string out;
    out.reserve(source.size());

    std::size_t pos = 0;
    while (pos < source.size()) {
        // Find the next newline so we work line-by-line.
        const std::size_t lineEnd = source.find('\n', pos);
        const std::string_view line(
            source.data() + pos,
            (lineEnd == std::string::npos ? source.size() : lineEnd) - pos
        );

        // Check for `#include "name"` after stripping leading whitespace.
        std::size_t cursor = 0;
        while (cursor < line.size() && (line[cursor] == ' ' || line[cursor] == '\t')) {
            ++cursor;
        }
        constexpr std::string_view kIncludeKeyword = "#include";
        bool handled = false;
        if (cursor + kIncludeKeyword.size() < line.size() &&
            line.substr(cursor, kIncludeKeyword.size()) == kIncludeKeyword) {
            cursor += kIncludeKeyword.size();
            while (cursor < line.size() && (line[cursor] == ' ' || line[cursor] == '\t')) {
                ++cursor;
            }
            if (cursor < line.size() && line[cursor] == '"') {
                ++cursor;
                const std::size_t quoteEnd = line.find('"', cursor);
                if (quoteEnd != std::string_view::npos) {
                    const std::string headerName(line.substr(cursor, quoteEnd - cursor));
                    const std::filesystem::path headerPath = baseDir / headerName;
                    out += "// === begin include: " + headerName + " ===\n";
                    out += loadAndPreprocessMetalSource(headerPath.string(), visited);
                    out += "// === end include: " + headerName + " ===\n";
                    handled = true;
                }
            }
        }

        if (!handled) {
            out.append(line.data(), line.size());
            out.push_back('\n');
        }

        if (lineEnd == std::string::npos) {
            break;
        }
        pos = lineEnd + 1;
    }
    return out;
}

MTL::Library *loadMetalLibrary(const std::string &filepath) {
    static std::unordered_map<std::string, MTL::Library *> s_libraryCache;
    const auto cached = s_libraryCache.find(filepath);
    if (cached != s_libraryCache.end()) {
        return cached->second;
    }

    std::unordered_set<std::string> visited;
    const std::string source = loadAndPreprocessMetalSource(filepath, visited);
    NS::Error *error = nullptr;
    NS::String *nsSource = NS::String::string(source.c_str(), NS::UTF8StringEncoding);
    MTL::Library *library = metalDevice()->newLibrary(nsSource, nullptr, &error);
    if (library == nullptr) {
        const char *description =
            error != nullptr && error->localizedDescription() != nullptr
                ? error->localizedDescription()->utf8String()
                : "<unknown Metal compiler error>";
        IRE_LOG_ERROR("Metal shader compile failed for '{}': {}", filepath, description);
        throw std::runtime_error(
            "Metal shader library creation failed for '" + filepath + "': " + description
        );
    }
    s_libraryCache[filepath] = library;
    return library;
}

std::uint32_t nextMetalPipelineHandle() {
    static std::uint32_t s_nextHandle = 1;
    return s_nextHandle++;
}

std::size_t combineHash(std::size_t seed, std::uint64_t value) {
    return seed ^ (std::hash<std::uint64_t>{}(value) + 0x9e3779b97f4a7c15ULL + (seed << 6) + (seed >> 2));
}

} // namespace

std::size_t MetalRenderPipelineKeyHash::operator()(const MetalRenderPipelineKey &key) const noexcept {
    std::size_t seed = 0;
    seed = combineHash(seed, static_cast<std::uint64_t>(key.colorPixelFormat_));
    seed = combineHash(seed, static_cast<std::uint64_t>(key.depthPixelFormat_));
    seed = combineHash(seed, static_cast<std::uint64_t>(key.entityIdPixelFormat_));
    seed = combineHash(seed, key.blendingEnabled_ ? 1U : 0U);
    const MetalVertexLayoutSignature &layout = key.vertexLayout_;
    seed = combineHash(seed, layout.attributeCount_);
    seed = combineHash(seed, layout.stride_);
    for (std::uint32_t i = 0; i < layout.attributeCount_; ++i) {
        const MetalVertexAttributeSignature &attribute = layout.attributes_[i];
        seed = combineHash(seed, static_cast<std::uint64_t>(attribute.format_));
        seed = combineHash(seed, attribute.offset_);
        seed = combineHash(seed, attribute.bufferIndex_);
    }
    return seed;
}

class MetalShaderPipelineImpl final : public ShaderPipelineImpl, public MetalPipelineStateProvider {
  public:
    explicit MetalShaderPipelineImpl(const std::vector<ShaderStage> &stages)
        : m_handle(nextMetalPipelineHandle()) {
        for (const ShaderStage &stage : stages) {
            const std::string metalFile = metalShaderFileForStage(stage);
            const std::string functionName = metalFunctionNameForStage(stage);
            MTL::Library *library = loadMetalLibrary(metalFile);
            NS::String *nsFunctionName = NS::String::string(functionName.c_str(), NS::UTF8StringEncoding);
            MTL::Function *function = library->newFunction(nsFunctionName);
            if (function == nullptr) {
                throw std::runtime_error(
                    "Metal shader function '" + functionName + "' was not found in '" +
                    metalFile + "'"
                );
            }

            switch (stage.getType()) {
                case ShaderType::VERTEX:
                    m_vertexFunction = function;
                    break;
                case ShaderType::FRAGMENT:
                    m_fragmentFunction = function;
                    break;
                case ShaderType::COMPUTE:
                    m_computeFunction = function;
                    m_computeThreadsPerThreadgroup = threadgroupSizeForFunctionName(functionName);
                    m_usesImageAtomicScratch = functionUsesImageAtomicScratch(functionName);
                    break;
                case ShaderType::GEOMETRY:
                    function->release();
                    IR_ASSERT(false, "Metal geometry shaders are not supported");
                    break;
            }
        }
    }

    ~MetalShaderPipelineImpl() override {
        for (auto &[_, pipelineState] : m_renderStates) {
            if (pipelineState != nullptr) {
                pipelineState->release();
            }
        }
        if (m_computeState != nullptr) {
            m_computeState->release();
            m_computeState = nullptr;
        }
        if (m_vertexFunction != nullptr) {
            m_vertexFunction->release();
            m_vertexFunction = nullptr;
        }
        if (m_fragmentFunction != nullptr) {
            m_fragmentFunction->release();
            m_fragmentFunction = nullptr;
        }
        if (m_computeFunction != nullptr) {
            m_computeFunction->release();
            m_computeFunction = nullptr;
        }
    }

    void use() override {
        setActiveMetalPipeline(this);
    }

    std::uint32_t getHandle() const override {
        return m_handle;
    }

    bool isComputePipeline() const override {
        return m_computeFunction != nullptr;
    }

    MTL::Size getThreadsPerThreadgroup() const override {
        return m_computeThreadsPerThreadgroup;
    }

    bool usesImageAtomicScratch() const override {
        return m_usesImageAtomicScratch;
    }

    MTL::RenderPipelineState *getRenderPipelineState(
        const MetalRenderPipelineKey &key,
        const MTL::VertexDescriptor *vertexDescriptor
    ) override {
        if (m_vertexFunction == nullptr || m_fragmentFunction == nullptr || vertexDescriptor == nullptr) {
            return nullptr;
        }
        const auto cached = m_renderStates.find(key);
        if (cached != m_renderStates.end()) {
            return cached->second;
        }

        auto *descriptor = MTL::RenderPipelineDescriptor::alloc()->init();
        descriptor->setVertexFunction(m_vertexFunction);
        descriptor->setFragmentFunction(m_fragmentFunction);
        descriptor->setVertexDescriptor(vertexDescriptor);
        auto *colorAttachment = descriptor->colorAttachments()->object(0);
        colorAttachment->setPixelFormat(key.colorPixelFormat_);
        if (key.entityIdPixelFormat_ != MTL::PixelFormatInvalid) {
            auto *attachment = descriptor->colorAttachments()->object(1);
            attachment->setPixelFormat(key.entityIdPixelFormat_);
            attachment->setBlendingEnabled(false);
        }
        // Matches GL's glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA),
        // which applies the same factors to RGB and alpha.
        colorAttachment->setBlendingEnabled(key.blendingEnabled_);
        if (key.blendingEnabled_) {
            colorAttachment->setSourceRGBBlendFactor(MTL::BlendFactorSourceAlpha);
            colorAttachment->setDestinationRGBBlendFactor(MTL::BlendFactorOneMinusSourceAlpha);
            colorAttachment->setSourceAlphaBlendFactor(MTL::BlendFactorSourceAlpha);
            colorAttachment->setDestinationAlphaBlendFactor(MTL::BlendFactorOneMinusSourceAlpha);
        }
        // Depth-only: stencil is unused engine-wide, so `createRenderEncoder`
        // never sets a stencil attachment. Metal requires a pipeline state's
        // stencil pixel format to stay `Invalid` while no stencil texture is
        // attached, so declaring one here aborts under `MTL_DEBUG_LAYER=1`.
        if (key.depthPixelFormat_ != MTL::PixelFormatInvalid) {
            descriptor->setDepthAttachmentPixelFormat(key.depthPixelFormat_);
        }

        NS::Error *error = nullptr;
        MTL::RenderPipelineState *pipelineState =
            consumeMetalRenderPipelineFailureForTesting()
                ? nullptr
                : metalDevice()->newRenderPipelineState(descriptor, &error);
        descriptor->release();

        if (pipelineState == nullptr) {
            const char *description =
                error != nullptr && error->localizedDescription() != nullptr
                    ? error->localizedDescription()->utf8String()
                    : "<unknown Metal pipeline error>";
            const std::string pipelineDescription =
                "vertex='" + std::string(m_vertexFunction->name()->utf8String()) +
                "', fragment='" + std::string(m_fragmentFunction->name()->utf8String()) +
                "', colorFormat=" + std::to_string(static_cast<int>(key.colorPixelFormat_)) +
                ", depthFormat=" + std::to_string(static_cast<int>(key.depthPixelFormat_));
            IRE_LOG_ERROR(
                "Metal render pipeline creation failed ({}): {}",
                pipelineDescription,
                description
            );
            throw std::runtime_error(
                "Metal render pipeline creation failed (" + pipelineDescription + "): " +
                description
            );
        }
        m_renderStates.emplace(key, pipelineState);
        return pipelineState;
    }

    std::size_t renderPipelineStateCount() const override {
        return m_renderStates.size();
    }

    MTL::ComputePipelineState *getComputePipelineState() override {
        if (m_computeFunction == nullptr) {
            return nullptr;
        }
        if (m_computeState != nullptr) {
            return m_computeState;
        }

        NS::Error *error = nullptr;
        MTL::ComputePipelineState *pipelineState =
            metalDevice()->newComputePipelineState(m_computeFunction, &error);
        if (pipelineState == nullptr) {
            const char *description =
                error != nullptr && error->localizedDescription() != nullptr
                    ? error->localizedDescription()->utf8String()
                    : "<unknown>";
            throw std::runtime_error(
                "Metal compute pipeline creation failed for '" +
                std::string(m_computeFunction->name()->utf8String()) + "': " + description
            );
        }
        const auto threads = m_computeThreadsPerThreadgroup;
        const auto threadCount = threads.width * threads.height * threads.depth;
        const auto threadLimit = pipelineState->maxTotalThreadsPerThreadgroup();
        if (threadCount > threadLimit) {
            pipelineState->release();
            // Resizing independently would invalidate the shader's lane and indirect-grid math.
            throw std::runtime_error(
                "Metal compute pipeline '" + std::string(m_computeFunction->name()->utf8String()) +
                "' requires " + std::to_string(threadCount) + " threads per threadgroup, but supports " +
                std::to_string(threadLimit)
            );
        }
        m_computeState = pipelineState;
        return m_computeState;
    }

  private:
    std::uint32_t m_handle = 0;
    MTL::Function *m_vertexFunction = nullptr;
    MTL::Function *m_fragmentFunction = nullptr;
    MTL::Function *m_computeFunction = nullptr;
    MTL::ComputePipelineState *m_computeState = nullptr;
    MTL::Size m_computeThreadsPerThreadgroup = MTL::Size(1, 1, 1);
    bool m_usesImageAtomicScratch = false;
    std::unordered_map<MetalRenderPipelineKey, MTL::RenderPipelineState *, MetalRenderPipelineKeyHash>
        m_renderStates;
};

std::unique_ptr<ShaderPipelineImpl> createShaderPipelineImpl(const std::vector<ShaderStage> &stages) {
    return std::make_unique<MetalShaderPipelineImpl>(stages);
}

void compileMetalRenderPipelineForTesting(
    const char *vertexShaderPath, const char *fragmentShaderPath
) {
    MetalShaderPipelineImpl pipeline({
        ShaderStage{vertexShaderPath, ShaderType::VERTEX},
        ShaderStage{fragmentShaderPath, ShaderType::FRAGMENT},
    });
    auto *vertexDescriptor = MTL::VertexDescriptor::alloc()->init();
    MetalRenderPipelineKey key{};
    key.colorPixelFormat_ = MTL::PixelFormatBGRA8Unorm;
    try {
        pipeline.getRenderPipelineState(key, vertexDescriptor);
    } catch (...) {
        vertexDescriptor->release();
        throw;
    }
    vertexDescriptor->release();
}

} // namespace IRRender
