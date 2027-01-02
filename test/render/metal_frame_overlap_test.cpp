// Metal frames in flight: uploads, readbacks and destruction issued while an
// earlier frame is still executing leave that frame's bytes intact, and the
// queue stays bounded without a drawable.

#include <gtest/gtest.h>

#if defined(IR_GRAPHICS_METAL)

#include "common/headless_gpu.hpp"

#include <irreden/profile/profile_report.hpp>
#include <irreden/render/buffer.hpp>
#include <irreden/render/input_latency.hpp>
#include <irreden/render/ir_render_enums.hpp>
#include <irreden/render/metal/metal_runtime.hpp>
#include <irreden/render/render_device.hpp>
#include <irreden/render/texture.hpp>

#include <array>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <cstring>
#include <memory>
#include <optional>
#include <thread>
#include <time.h>
#include <vector>

namespace {

using IRTest::readWords;
using IRTest::snapshotClearTexture;
using MetalFrameOverlapTest = IRTest::HeadlessMetalTest;

// Null is a failure, never a skip: the gate is what holds a frame on the GPU.
MTL::SharedEvent *newMetalGate() {
    auto *gate = IRRender::metalDevice()->newSharedEvent();
    EXPECT_NE(gate, nullptr)
        << "Metal created no shared event. macOS has one supply of 65535 for the whole host, and "
           "any running program can hold them all. Read `ioclasscount IOSurfaceSharedEvent`; at "
           "65535, quit the program that holds them (docs/design/metal-frame-overlap.md, \"Shared "
           "event supply\").";
    return gate;
}

std::thread startDelayedMetalGateSignal(MTL::SharedEvent *gate, std::atomic_bool &canRelease) {
    return std::thread([gate, &canRelease]() {
        while (!canRelease.load(std::memory_order_acquire)) {
            std::this_thread::yield();
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(20));
        gate->setSignaledValue(1);
    });
}

TEST_F(MetalFrameOverlapTest, ExecutingFrameKeepsOldBufferBytesAndStagingSlices) {
    using namespace IRRender;
    device_->setGpuFrameTimingEnabled(true);
    device_->prepareCpuFrame(true);
    const std::array<std::uint32_t, 4> oldBytes{11, 22, 33, 44};
    const std::array<std::uint32_t, 4> newBytes{55, 66, 77, 88};
    Buffer source(oldBytes.data(), sizeof(oldBytes), BUFFER_STORAGE_DYNAMIC);
    Buffer snapshot(nullptr, sizeof(oldBytes), BUFFER_STORAGE_DYNAMIC);
    auto *gate = newMetalGate();
    ASSERT_NE(gate, nullptr);
    metalCommandBuffer()->encodeWait(gate, 1);
    device_->copyBufferSubData(&source, 0, &snapshot, 0, sizeof(oldBytes));
    const auto staging = stageMetalUpload(oldBytes.data(), sizeof(oldBytes));
    const auto serial = device_->submissionSerial();
    device_->setPresentingFrame(1);
    device_->present();
    EXPECT_LT(device_->completedSubmissionSerial(), serial);
    EXPECT_EQ(device_->framesInFlight(), 1u);
    source.subData(0, sizeof(newBytes), newBytes.data());
    const auto nextStaging = stageMetalUpload(newBytes.data(), sizeof(newBytes));
    EXPECT_NE(staging.buffer_, nextStaging.buffer_);
    EXPECT_EQ(std::memcmp(staging.contents(), oldBytes.data(), sizeof(oldBytes)), 0);
    gate->setSignaledValue(1);
    device_->finish();
    gate->release();
    EXPECT_EQ(readWords(snapshot, 4), std::vector<std::uint32_t>(oldBytes.begin(), oldBytes.end()));
    EXPECT_EQ(readWords(source, 4), std::vector<std::uint32_t>(newBytes.begin(), newBytes.end()));
    EXPECT_GE(device_->completedSubmissionSerial(), serial);
    EXPECT_EQ(device_->framesInFlight(), 0u);
    device_->setGpuFrameTimingEnabled(false);
}

TEST_F(MetalFrameOverlapTest, BufferReadbackJoinsSubmittedWorkWithoutCommittingRecordingFrame) {
    using namespace IRRender;
    device_->setGpuFrameTimingEnabled(true);
    device_->prepareCpuFrame(true);
    const std::array<std::uint32_t, 4> expected{11, 22, 33, 44};
    Buffer source(expected.data(), sizeof(expected), BUFFER_STORAGE_DYNAMIC);
    Buffer snapshot(nullptr, sizeof(expected), BUFFER_STORAGE_DYNAMIC);
    auto *gate = newMetalGate();
    ASSERT_NE(gate, nullptr);
    metalCommandBuffer()->encodeWait(gate, 1);
    device_->copyBufferSubData(&source, 0, &snapshot, 0, sizeof(expected));
    std::atomic_bool canReleaseGate = false;
    std::thread releaseGate = startDelayedMetalGateSignal(gate, canReleaseGate);
    device_->present();
    EXPECT_EQ(device_->framesInFlight(), 1u);
    canReleaseGate.store(true, std::memory_order_release);
    const auto actual = readWords(snapshot, expected.size());
    releaseGate.join();
    gate->release();

    EXPECT_EQ(actual, std::vector<std::uint32_t>(expected.begin(), expected.end()));
    EXPECT_EQ(device_->framesInFlight(), 0u);
    EXPECT_NE(metalCommandBuffer(), nullptr);
    device_->finish();
    device_->setGpuFrameTimingEnabled(false);
}

TEST_F(MetalFrameOverlapTest, TextureReadbackJoinsSubmittedWorkWithoutCommittingRecordingFrame) {
    using namespace IRRender;
    device_->setGpuFrameTimingEnabled(true);
    Texture2D texture{TextureKind::TEXTURE_2D, 4, 1, TextureFormat::RGBA8};
    const std::array<std::uint32_t, 4> initial{};
    const std::array<std::uint32_t, 4> expected{
        0x11223344u,
        0x55667788u,
        0x99AABBCCu,
        0xDDEEFF00u,
    };
    texture.subImage2D(
        0,
        0,
        4,
        1,
        PixelDataFormat::RGBA,
        PixelDataType::UNSIGNED_BYTE,
        initial.data()
    );
    device_->finish();
    device_->prepareCpuFrame(true);
    auto *gate = newMetalGate();
    ASSERT_NE(gate, nullptr);
    metalCommandBuffer()->encodeWait(gate, 1);
    texture.subImage2D(
        0,
        0,
        4,
        1,
        PixelDataFormat::RGBA,
        PixelDataType::UNSIGNED_BYTE,
        expected.data()
    );
    std::atomic_bool canReleaseGate = false;
    std::thread releaseGate = startDelayedMetalGateSignal(gate, canReleaseGate);
    device_->present();
    EXPECT_EQ(device_->framesInFlight(), 1u);
    canReleaseGate.store(true, std::memory_order_release);
    std::array<std::uint32_t, 4> actual{};
    texture.getSubImage2D(
        0,
        0,
        4,
        1,
        PixelDataFormat::RGBA,
        PixelDataType::UNSIGNED_BYTE,
        actual.data()
    );
    releaseGate.join();
    gate->release();

    EXPECT_EQ(actual, expected);
    EXPECT_EQ(device_->framesInFlight(), 0u);
    EXPECT_NE(metalCommandBuffer(), nullptr);
    device_->finish();
    device_->setGpuFrameTimingEnabled(false);
}

TEST_F(MetalFrameOverlapTest, TextureUploadCannotChangeAnExecutingFramesSnapshot) {
    using namespace IRRender;
    Texture2D texture{TextureKind::TEXTURE_2D, 64, 1, TextureFormat::RGBA8};
    const std::array<std::uint32_t, 64> oldBytes{};
    std::array<std::uint32_t, 64> newBytes;
    newBytes.fill(0xFFFFFFFFu);
    texture.subImage2D(
        0,
        0,
        64,
        1,
        PixelDataFormat::RGBA,
        PixelDataType::UNSIGNED_BYTE,
        oldBytes.data()
    );
    device_->finish();
    device_->prepareCpuFrame(true);
    Buffer snapshot(nullptr, sizeof(oldBytes), BUFFER_STORAGE_DYNAMIC);
    auto *gate = newMetalGate();
    ASSERT_NE(gate, nullptr);
    metalCommandBuffer()->encodeWait(gate, 1);
    snapshotClearTexture(texture, snapshot, 4);
    device_->present();
    texture.subImage2D(
        0,
        0,
        64,
        1,
        PixelDataFormat::RGBA,
        PixelDataType::UNSIGNED_BYTE,
        newBytes.data()
    );
    gate->setSignaledValue(1);
    device_->finish();
    gate->release();
    EXPECT_EQ(readWords(snapshot, 64), std::vector<std::uint32_t>(64, 0u));
    std::array<std::uint32_t, 64> after{};
    texture.getSubImage2D(
        0,
        0,
        64,
        1,
        PixelDataFormat::RGBA,
        PixelDataType::UNSIGNED_BYTE,
        after.data()
    );
    EXPECT_EQ(after, newBytes);
}

TEST_F(MetalFrameOverlapTest, VolumeUploadCannotChangeAnExecutingFramesSnapshot) {
    using namespace IRRender;
    Texture3D texture{TextureKind::TEXTURE_3D, 64, 1, 2, TextureFormat::RGBA8};
    const std::vector<std::uint32_t> oldBytes(128, 7u);
    const std::vector<std::uint32_t> newBytes(128, 19u);
    texture
        .subImage3D(64, 1, 2, PixelDataFormat::RGBA, PixelDataType::UNSIGNED_BYTE, oldBytes.data());
    device_->finish();
    device_->prepareCpuFrame(true);
    texture.bind(0);
    auto *native = boundMetalTexture(0);
    Buffer snapshot(nullptr, 512, BUFFER_STORAGE_DYNAMIC);
    auto *gate = newMetalGate();
    ASSERT_NE(gate, nullptr);
    metalCommandBuffer()->encodeWait(gate, 1);
    auto *blit = metalCommandBuffer()->blitCommandEncoder();
    blit->copyFromTexture(
        native,
        0,
        0,
        MTL::Origin::Make(0, 0, 0),
        MTL::Size::Make(64, 1, 2),
        static_cast<MTL::Buffer *>(snapshot.getNativeBuffer()),
        0,
        256,
        256
    );
    blit->endEncoding();
    device_->present();
    texture
        .subImage3D(64, 1, 2, PixelDataFormat::RGBA, PixelDataType::UNSIGNED_BYTE, newBytes.data());
    gate->setSignaledValue(1);
    device_->finish();
    gate->release();
    EXPECT_EQ(readWords(snapshot, 128), oldBytes);
    std::vector<std::uint32_t> after(128);
    native->getBytes(after.data(), 256, 256, MTL::Region::Make3D(0, 0, 0, 64, 1, 2), 0, 0);
    EXPECT_EQ(after, newBytes);
}

TEST_F(MetalFrameOverlapTest, SubmittedCommandsRetainDestroyedResources) {
    using namespace IRRender;
    device_->prepareCpuFrame(true);
    const std::array<std::uint32_t, 4> bytes{11, 22, 33, 44};
    auto source = std::make_unique<Buffer>(bytes.data(), sizeof(bytes), BUFFER_STORAGE_DYNAMIC);
    Buffer snapshot(nullptr, sizeof(bytes), BUFFER_STORAGE_DYNAMIC);
    auto texture =
        std::make_unique<Texture2D>(TextureKind::TEXTURE_2D, 64, 1, TextureFormat::RGBA8);
    const std::array<std::uint32_t, 64> pixels{};
    texture->subImage2D(
        0,
        0,
        64,
        1,
        PixelDataFormat::RGBA,
        PixelDataType::UNSIGNED_BYTE,
        pixels.data()
    );
    Buffer textureSnapshot(nullptr, sizeof(pixels), BUFFER_STORAGE_DYNAMIC);
    auto *gate = newMetalGate();
    ASSERT_NE(gate, nullptr);
    metalCommandBuffer()->encodeWait(gate, 1);
    EXPECT_TRUE(metalCommandBuffer()->retainedReferences());
    device_->copyBufferSubData(source.get(), 0, &snapshot, 0, sizeof(bytes));
    snapshotClearTexture(*texture, textureSnapshot, 4);
    device_->present();
    source.reset();
    texture.reset();
    gate->setSignaledValue(1);
    device_->finish();
    gate->release();
    EXPECT_EQ(readWords(snapshot, 4), std::vector<std::uint32_t>(bytes.begin(), bytes.end()));
    EXPECT_EQ(readWords(textureSnapshot, 64), std::vector<std::uint32_t>(64, 0u));
}

TEST_F(MetalFrameOverlapTest, MissingDrawableKeepsCopiesOrderedAndQueueBounded) {
    using namespace IRRender;
    device_->setGpuFrameTimingEnabled(true);
    const std::array<std::uint32_t, 4> bytes{11, 22, 33, 44};
    Buffer source(bytes.data(), sizeof(bytes), BUFFER_STORAGE_DYNAMIC);
    Buffer snapshot(nullptr, sizeof(bytes), BUFFER_STORAGE_DYNAMIC);
    for (int frame = 0; frame < 6; ++frame) {
        device_->prepareCpuFrame(true);
        device_->beginFrame();
        EXPECT_EQ(metalDrawable(), nullptr);
        EXPECT_FALSE(device_->drawableWaitSeconds().has_value());
        EXPECT_NE(metalCommandBuffer(), nullptr);
        device_->copyBufferSubData(&source, 0, &snapshot, 0, sizeof(bytes));
        device_->setPresentingFrame(frame + 1);
        device_->present();
        EXPECT_LE(device_->framesInFlight(), 1u);
    }
    device_->finish();
    EXPECT_EQ(readWords(snapshot, 4), std::vector<std::uint32_t>(bytes.begin(), bytes.end()));
    EXPECT_EQ(device_->framesInFlight(), 0u);
    EXPECT_EQ(device_->gpuFrameTimingStats().validFrames_, 6u);
    device_->setGpuFrameTimingEnabled(false);
}

// A zero drawable size makes CAMetalLayer::nextDrawable() itself return null;
// the same layer at a real size is the control that acquisition is timed.
TEST_F(MetalFrameOverlapTest, ANullDrawableAcquisitionIsASkippedFrameWithNoWaitSample) {
    using namespace IRRender;
    NS::AutoreleasePool *pool = NS::AutoreleasePool::alloc()->init();
    CA::MetalLayer *layer = CA::MetalLayer::layer()->retain();
    layer->setDevice(metalDevice());
    layer->setPixelFormat(MTL::PixelFormatBGRA8Unorm);
    layer->setDrawableSize(CGSizeMake(0, 0));
    setMetalLayerForTesting(layer);
    resetMetalDeviceErrorStatsForTesting();

    device_->prepareCpuFrame(true);
    device_->beginFrame();
    EXPECT_EQ(metalDrawable(), nullptr);
    EXPECT_FALSE(device_->drawableWaitSeconds().has_value());
    EXPECT_EQ(metalDeviceErrorStats().skippedFrames_, 1u);
    EXPECT_NE(metalCommandBuffer(), nullptr);
    device_->setPresentingFrame(1);
    device_->present();

    layer->setDrawableSize(CGSizeMake(4, 4));
    device_->prepareCpuFrame(true);
    device_->beginFrame();
    EXPECT_NE(metalDrawable(), nullptr);
    ASSERT_TRUE(device_->drawableWaitSeconds().has_value());
    EXPECT_GE(*device_->drawableWaitSeconds(), 0.0);
    EXPECT_EQ(metalDeviceErrorStats().skippedFrames_, 1u);
    device_->setPresentingFrame(2);
    device_->present();
    device_->finish();

    setMetalLayerForTesting(nullptr);
    layer->release();
    pool->release();
}

TEST_F(MetalFrameOverlapTest, LiveResizeFramesUseNewDrawablesWithoutBlockedPollTime) {
    using namespace IRRender;
    NS::AutoreleasePool *pool = NS::AutoreleasePool::alloc()->init();
    CA::MetalLayer *layer = CA::MetalLayer::layer()->retain();
    layer->setDevice(metalDevice());
    layer->setPixelFormat(MTL::PixelFormatBGRA8Unorm);
    layer->setDrawableSize(CGSizeMake(4, 4));
    setMetalLayerForTesting(layer);
    resetMetalDeviceErrorStatsForTesting();
    device_->setGpuFrameTimingEnabled(true);

    device_->prepareCpuFrame(true);
    std::this_thread::sleep_for(std::chrono::milliseconds(100));
    device_->beginFrame();
    device_->setPresentingFrame(1);
    device_->present();
    const auto blockedControl = device_->frameOverlapRecord();
    ASSERT_TRUE(blockedControl.has_value());
    EXPECT_GE(blockedControl->cpuSampleMs_, 100.0f);

    const std::uint64_t skippedBefore = metalDeviceErrorStats().skippedFrames_;
    for (int frame = 0; frame < 120; ++frame) {
        const int extent = 4 + frame % 2;
        resizeMetalDrawable(extent, extent + 1);
        device_->prepareCpuFrame(true);
        device_->setLiveResizePresent(true);
        device_->beginFrame();
        auto *drawable = metalDrawable();
        ASSERT_NE(drawable, nullptr);
        EXPECT_EQ(drawable->texture()->width(), static_cast<NS::UInteger>(extent));
        EXPECT_EQ(drawable->texture()->height(), static_cast<NS::UInteger>(extent + 1));
        device_->setPresentingFrame(static_cast<std::uint64_t>(frame + 2));
        device_->present();
        device_->setLiveResizePresent(false);

        const auto record = device_->frameOverlapRecord();
        ASSERT_TRUE(record.has_value());
        EXPECT_LT(record->cpuSampleMs_, 100.0f);
        EXPECT_LE(device_->framesInFlight(), 1u);
        EXPECT_EQ(metalDeviceErrorStats().skippedFrames_, skippedBefore);
    }
    device_->finish();
    device_->setGpuFrameTimingEnabled(false);
    setMetalLayerForTesting(nullptr);
    layer->release();
    pool->release();
}

TEST_F(MetalFrameOverlapTest, RecordingCommandBufferSurvivesAnAutoreleasePoolDrain) {
    using namespace IRRender;
    Buffer upload(nullptr, sizeof(std::uint32_t), BUFFER_STORAGE_DYNAMIC);
    for (std::uint32_t frame = 0; frame < 50; ++frame) {
        NS::AutoreleasePool *pool = NS::AutoreleasePool::alloc()->init();
        device_->prepareCpuFrame(true);
        upload.subData(0, sizeof(frame), &frame);
        device_->setPresentingFrame(frame * 2 + 1);
        device_->present();
        pool->release();

        const std::uint32_t next = frame + 1;
        device_->prepareCpuFrame(true);
        upload.subData(0, sizeof(next), &next);
        device_->setPresentingFrame(frame * 2 + 2);
        device_->present();
    }
    device_->finish();
}

double threadCpuSeconds() {
    return static_cast<double>(clock_gettime_nsec_np(CLOCK_THREAD_CPUTIME_ID)) * 1e-9;
}

struct GatedFrame {
    std::optional<IRProfile::FrameOverlapRecord> record_;
    double startWallSeconds_ = 0.0;
    double startCpuSeconds_ = 0.0;
};

// Each frame's GPU work waits on a shared event that a helper thread signals
// @p gpuSeconds after the frame's present(), so the predictor sees a GPU frame
// of about that length. Frame i spends @p cpuSecondsPerFrame[i] between its
// start and its present(), and almost nothing past the end of the list.
std::vector<GatedFrame> runGatedFrames(
    IRRender::RenderDevice &device,
    int frames,
    double gpuSeconds,
    const std::vector<double> &cpuSecondsPerFrame = {}
) {
    using namespace IRRender;
    auto *gate = newMetalGate();
    if (gate == nullptr) {
        return std::vector<GatedFrame>(static_cast<std::size_t>(frames));
    }
    std::vector<GatedFrame> result;
    std::thread signaler;
    for (int frame = 1; frame <= frames; ++frame) {
        GatedFrame gated;
        const double wallStart = steadyClockSeconds();
        const double cpuStart = threadCpuSeconds();
        device.prepareCpuFrame(true);
        gated.startWallSeconds_ = steadyClockSeconds() - wallStart;
        gated.startCpuSeconds_ = threadCpuSeconds() - cpuStart;
        metalCommandBuffer()->encodeWait(gate, static_cast<std::uint64_t>(frame));
        device.setPresentingFrame(static_cast<std::uint64_t>(frame));
        const std::size_t index = static_cast<std::size_t>(frame - 1);
        if (index < cpuSecondsPerFrame.size()) {
            std::this_thread::sleep_for(std::chrono::duration<double>(cpuSecondsPerFrame[index]));
        }
        // present() joins the preceding frame, so the signaler that releases
        // it has fired by now and joining it adds nothing to the CPU sample.
        device.present();
        gated.record_ = device.frameOverlapRecord();
        result.push_back(gated);
        if (signaler.joinable()) {
            signaler.join();
        }
        signaler = std::thread([gate, frame, gpuSeconds]() {
            std::this_thread::sleep_for(std::chrono::duration<double>(gpuSeconds));
            gate->setSignaledValue(static_cast<std::uint64_t>(frame));
        });
    }
    signaler.join();
    device.finish();
    gate->release();
    return result;
}

bool startsLong(const GatedFrame &frame) {
    return frame.record_.has_value() &&
           frame.record_->start_ == IRProfile::FrameOverlapStart::LONG_LEAD;
}

TEST_F(MetalFrameOverlapTest, WithoutFrameTimingAFrameRecordsNoOverlap) {
    device_->setGpuFrameTimingEnabled(false);
    device_->prepareCpuFrame(true);
    device_->setPresentingFrame(1);
    device_->present();
    EXPECT_FALSE(device_->frameOverlapRecord().has_value());
    device_->finish();
}

TEST_F(MetalFrameOverlapTest, ASerializedFrameRecordsAJoinedStartAndItsOwnJoin) {
    device_->setGpuFrameTimingEnabled(true);
    device_->prepareCpuFrame(false);
    device_->setPresentingFrame(1);
    device_->present();
    const auto record = device_->frameOverlapRecord();
    ASSERT_TRUE(record.has_value());
    EXPECT_EQ(record->start_, IRProfile::FrameOverlapStart::JOINED);
    EXPECT_FALSE(record->hasEstimates_);
    EXPECT_TRUE(record->presented_);
    EXPECT_FALSE(record->leftInFlight_);
    EXPECT_GE(record->cpuSampleMs_, 0.0f);
    EXPECT_GE(record->cpuOnCpuMs_, 0.0f);
    EXPECT_GE(record->startCore_, 0);
    EXPECT_GE(record->presentCore_, 0);
    EXPECT_EQ(device_->framesInFlight(), 0u);
    device_->setGpuFrameTimingEnabled(false);
}

TEST_F(MetalFrameOverlapTest, OverlapRecordsFollowThePredictorFromStartupToALead) {
    device_->setGpuFrameTimingEnabled(true);
    const auto frames = runGatedFrames(*device_, 6, 0.020);
    ASSERT_EQ(frames.size(), 6u);
    for (const GatedFrame &frame : frames) {
        ASSERT_TRUE(frame.record_.has_value());
        EXPECT_TRUE(frame.record_->presented_);
        EXPECT_TRUE(frame.record_->leftInFlight_);
        EXPECT_FALSE(frame.record_->cpuBound_);
    }
    // Nothing executes before the first frame; the second starts with the
    // first in flight and no GPU estimate yet.
    EXPECT_EQ(frames[0].record_->start_, IRProfile::FrameOverlapStart::JOINED);
    EXPECT_EQ(frames[1].record_->start_, IRProfile::FrameOverlapStart::UNPACED);
    EXPECT_FALSE(frames[1].record_->hasEstimates_);
    for (std::size_t i = 2; i < frames.size(); ++i) {
        const IRProfile::FrameOverlapRecord &record = *frames[i].record_;
        EXPECT_TRUE(
            record.start_ == IRProfile::FrameOverlapStart::SHORT_LEAD ||
            record.start_ == IRProfile::FrameOverlapStart::LONG_LEAD
        ) << "frame "
          << i;
        EXPECT_TRUE(record.hasEstimates_);
        EXPECT_GT(record.gpuEstimateMs_, 10.0f);
        EXPECT_LT(record.cpuEstimateMs_, record.gpuEstimateMs_);
        EXPECT_GT(record.leadMs_, 0.0f);
        EXPECT_GT(record.startWaitMs_, 5.0f);
        EXPECT_GE(record.cpuEstimateAfterMs_, 0.0f);
    }
    device_->setGpuFrameTimingEnabled(false);
}

TEST_F(MetalFrameOverlapTest, ALeadOverridePinsTheModeAndKeepsTheEstimates) {
    device_->setGpuFrameTimingEnabled(true);
    device_->setOverlapLeadOverride(IRRender::OverlapLeadOverride::LONG);
    const auto pinnedLong = runGatedFrames(*device_, 5, 0.020);
    device_->setOverlapLeadOverride(IRRender::OverlapLeadOverride::SHORT);
    const auto pinnedShort = runGatedFrames(*device_, 5, 0.020);
    device_->setOverlapLeadOverride(IRRender::OverlapLeadOverride::PREDICTED);
    // A CPU frame of almost nothing against a 20 ms GPU frame predicts the
    // short mode, so only the override can start these frames in long lead.
    for (std::size_t i = 2; i < 5; ++i) {
        ASSERT_TRUE(pinnedLong[i].record_.has_value());
        ASSERT_TRUE(pinnedShort[i].record_.has_value());
        EXPECT_EQ(pinnedLong[i].record_->start_, IRProfile::FrameOverlapStart::LONG_LEAD);
        EXPECT_EQ(pinnedShort[i].record_->start_, IRProfile::FrameOverlapStart::SHORT_LEAD);
        EXPECT_TRUE(pinnedLong[i].record_->hasEstimates_);
        EXPECT_GT(pinnedLong[i].record_->gpuEstimateMs_, 10.0f);
    }
    device_->setGpuFrameTimingEnabled(false);
}

TEST_F(MetalFrameOverlapTest, ASpinOnlyStartWaitSpendsItsWaitOnTheCpu) {
    device_->setGpuFrameTimingEnabled(true);
    const auto sleeping = runGatedFrames(*device_, 6, 0.020);
    device_->setOverlapStartWaitSpinOnly(true);
    const auto spinning = runGatedFrames(*device_, 6, 0.020);
    device_->setOverlapStartWaitSpinOnly(false);
    double sleepingWall = 0.0;
    double sleepingCpu = 0.0;
    double spinningWall = 0.0;
    std::uint32_t sleepingSleeps = 0;
    std::uint32_t spinningSleeps = 0;
    for (std::size_t i = 2; i < 6; ++i) {
        sleepingWall += sleeping[i].startWallSeconds_;
        sleepingCpu += sleeping[i].startCpuSeconds_;
        spinningWall += spinning[i].startWallSeconds_;
        ASSERT_TRUE(sleeping[i].record_.has_value());
        ASSERT_TRUE(spinning[i].record_.has_value());
        sleepingSleeps += sleeping[i].record_->startWaitSleeps_;
        spinningSleeps += spinning[i].record_->startWaitSleeps_;
        EXPECT_NE(spinning[i].record_->start_, IRProfile::FrameOverlapStart::JOINED);
    }
    EXPECT_GT(sleepingWall, 0.02);
    EXPECT_GT(spinningWall, 0.02);
    // A busy host may give a spinning thread any share of a core, so the
    // spin-only arm is judged by its sleep count, not its CPU time. One
    // default frame can start past its deadline, so the counts are totals.
    EXPECT_GT(sleepingSleeps, 0u);
    EXPECT_EQ(spinningSleeps, 0u);
    EXPECT_LT(sleepingCpu, 0.25 * sleepingWall) << sleepingCpu << " of " << sleepingWall;
    device_->setGpuFrameTimingEnabled(false);
}

// Against a 20 ms GPU frame long lead enters at 1.4 ms of CPU time and exits
// below 1.0 ms; 4 ms is well above both, and an idle frame well below.
constexpr double kGatedGpuSeconds = 0.020;
constexpr double kLongCpuSeconds = 0.004;

TEST_F(MetalFrameOverlapTest, LongCpuFramesEnterAndKeepLongLead) {
    device_->setGpuFrameTimingEnabled(true);
    const auto frames =
        runGatedFrames(*device_, 8, kGatedGpuSeconds, std::vector<double>(8, kLongCpuSeconds));
    // The second frame has no GPU estimate yet, so nothing can justify a lead.
    ASSERT_TRUE(frames[1].record_.has_value());
    EXPECT_EQ(frames[1].record_->start_, IRProfile::FrameOverlapStart::UNPACED);
    EXPECT_FALSE(frames[1].record_->hasEstimates_);
    for (std::size_t i = 2; i < frames.size(); ++i) {
        ASSERT_TRUE(frames[i].record_.has_value());
        EXPECT_EQ(frames[i].record_->start_, IRProfile::FrameOverlapStart::LONG_LEAD)
            << "frame " << i;
        EXPECT_GT(frames[i].record_->cpuSampleMs_, 3.0f);
        EXPECT_FALSE(frames[i].record_->cpuBound_);
    }
    device_->setGpuFrameTimingEnabled(false);
}

// Checks every paced frame from @p first against the estimates it read and the
// CPU sample the preceding frame recorded, and returns how many of them a short
// sample kept out of long lead while the estimate alone supported it. Host load
// lengthens an idle frame's sample, so the expected mode follows the recorded
// sample rather than the requested work.
int countFramesHeldShort(const std::vector<GatedFrame> &frames, std::size_t first, bool longLead) {
    constexpr float kEnterRatio = 0.07f;
    constexpr float kExitRatio = 0.05f;
    int heldShort = 0;
    for (std::size_t i = first; i < frames.size(); ++i) {
        const auto &record = frames[i].record_;
        const auto &previous = frames[i - 1].record_;
        if (!record.has_value() || !previous.has_value()) {
            ADD_FAILURE() << "frame " << i << " has no overlap record to compare";
            continue;
        }
        const bool startedLong = startsLong(frames[i]);
        if (!startedLong && record->start_ != IRProfile::FrameOverlapStart::SHORT_LEAD) {
            continue;
        }
        const float threshold = (longLead ? kExitRatio : kEnterRatio) * record->gpuEstimateMs_;
        const bool estimateIsLong = record->cpuEstimateMs_ >= threshold;
        const bool sampleIsLong = previous->cpuSampleMs_ >= threshold;
        EXPECT_EQ(startedLong, estimateIsLong && sampleIsLong)
            << "frame " << i << ": estimate " << record->cpuEstimateMs_ << " ms, sample "
            << previous->cpuSampleMs_ << " ms, threshold " << threshold << " ms";
        heldShort += estimateIsLong && !sampleIsLong ? 1 : 0;
        longLead = startedLong;
    }
    return heldShort;
}

TEST_F(MetalFrameOverlapTest, AShortLatestSampleEndsLongLeadWhileTheEstimateIsStillLong) {
    device_->setGpuFrameTimingEnabled(true);
    const auto frames =
        runGatedFrames(*device_, 16, kGatedGpuSeconds, std::vector<double>(6, kLongCpuSeconds));
    ASSERT_TRUE(startsLong(frames[5]));
    EXPECT_GT(countFramesHeldShort(frames, 6, true), 0);
    device_->setGpuFrameTimingEnabled(false);
}

TEST_F(MetalFrameOverlapTest, AShortLatestSampleKeepsShortLeadUnderALongEstimate) {
    device_->setGpuFrameTimingEnabled(true);
    device_->setOverlapLeadOverride(IRRender::OverlapLeadOverride::SHORT);
    const auto pinned =
        runGatedFrames(*device_, 6, kGatedGpuSeconds, std::vector<double>(6, kLongCpuSeconds));
    device_->setOverlapLeadOverride(IRRender::OverlapLeadOverride::PREDICTED);
    const auto predicted = runGatedFrames(*device_, 10, kGatedGpuSeconds);
    ASSERT_TRUE(pinned[5].record_.has_value());
    EXPECT_EQ(pinned[5].record_->start_, IRProfile::FrameOverlapStart::SHORT_LEAD);
    EXPECT_GT(countFramesHeldShort(predicted, 1, false), 0);
    device_->setGpuFrameTimingEnabled(false);
}

// Frames of a small copy, each reading its predecessor. The copy gives the GPU
// work after an injected delay, as a drawn frame does.
std::vector<IRProfile::FrameOverlapRecord>
runCopyFrames(IRRender::RenderDevice &device, int frames) {
    using namespace IRRender;
    const std::array<std::uint32_t, 4> bytes{11, 22, 33, 44};
    Buffer source(bytes.data(), sizeof(bytes), BUFFER_STORAGE_DYNAMIC);
    Buffer snapshot(nullptr, sizeof(bytes), BUFFER_STORAGE_DYNAMIC);
    std::vector<IRProfile::FrameOverlapRecord> records;
    for (int frame = 1; frame <= frames; ++frame) {
        device.prepareCpuFrame(true);
        device.beginFrame();
        device.copyBufferSubData(&source, 0, &snapshot, 0, sizeof(bytes));
        device.setPresentingFrame(static_cast<std::uint64_t>(frame));
        device.present();
        records.push_back(device.frameOverlapRecord().value());
    }
    device.finish();
    return records;
}

TEST_F(MetalFrameOverlapTest, AnInjectedGpuDelayLengthensOnlyTheChosenFrames) {
    device_->setGpuFrameTimingEnabled(true);
    device_->setOverlapCpuBoundFrames(true);
    device_->setGpuDelayInjection({.delayMs_ = 60.0, .firstFrame_ = 3, .frameInterval_ = 4});
    const auto records = runCopyFrames(*device_, 10);
    device_->setGpuDelayInjection({});
    device_->setOverlapCpuBoundFrames(false);
    // Frames 3 and 7 are held, so the frame after each joins for the delay. The
    // timer starts before the held frame's own CPU work, so most of it remains.
    for (std::size_t i = 1; i < records.size(); ++i) {
        const float waitedMs = records[i].startWaitMs_ + records[i].submitJoinMs_;
        if (i == 4 || i == 8) {
            EXPECT_GT(waitedMs, 30.0f) << "frame " << i;
        }
        EXPECT_TRUE(records[i].precedingEnded_) << "frame " << i;
    }
    // The first held frame reaches the estimate only at the limit.
    EXPECT_TRUE(records[4].gpuSampleLimited_);
    EXPECT_LT(records[5].gpuEstimateMs_, 30.0f);
    EXPECT_LT(records[4].startAfterGpuEndMs_, 0.0f);
    device_->setGpuFrameTimingEnabled(false);
}

TEST_F(MetalFrameOverlapTest, GpuDelayInjectionNeedsFrameTiming) {
    device_->setGpuFrameTimingEnabled(false);
    device_->setGpuDelayInjection({.delayMs_ = 2000.0, .firstFrame_ = 0, .frameInterval_ = 0});
    const double start = IRRender::steadyClockSeconds();
    device_->prepareCpuFrame(true);
    device_->beginFrame();
    device_->present();
    device_->finish();
    device_->setGpuDelayInjection({});
    EXPECT_LT(IRRender::steadyClockSeconds() - start, 1.5);
}

// Admission: with no GPU estimate the first overlapped frame stays in flight.
// Once the estimate exists, a frame whose CPU interval covers it joins in
// present() unless the measurement switch overlaps CPU-bound frames.
TEST_F(MetalFrameOverlapTest, CpuBoundAdmissionWaitsForAGpuEstimate) {
    using namespace IRRender;
    device_->setGpuFrameTimingEnabled(true);
    device_->setOverlapCpuBoundFrames(false);
    const std::array<std::uint32_t, 4> bytes{11, 22, 33, 44};
    Buffer source(bytes.data(), sizeof(bytes), BUFFER_STORAGE_DYNAMIC);
    Buffer snapshot(nullptr, sizeof(bytes), BUFFER_STORAGE_DYNAMIC);
    const auto cpuBoundFrame = [&](int frame) {
        device_->prepareCpuFrame(true);
        device_->copyBufferSubData(&source, 0, &snapshot, 0, sizeof(bytes));
        // Far longer than a four-word copy takes on the GPU.
        std::this_thread::sleep_for(std::chrono::milliseconds(40));
        device_->setPresentingFrame(frame);
        device_->present();
    };

    cpuBoundFrame(1);
    EXPECT_EQ(device_->framesInFlight(), 1u);
    cpuBoundFrame(2);
    EXPECT_EQ(device_->framesInFlight(), 0u);

    device_->setOverlapCpuBoundFrames(true);
    cpuBoundFrame(3);
    EXPECT_EQ(device_->framesInFlight(), 1u);

    device_->setOverlapCpuBoundFrames(false);
    device_->finish();
    EXPECT_EQ(device_->framesInFlight(), 0u);
    device_->setGpuFrameTimingEnabled(false);
}

} // namespace

#endif // IR_GRAPHICS_METAL
