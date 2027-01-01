#include <gtest/gtest.h>

#include "common/scoped_temp_dir.hpp"

#include <irreden/world/config.hpp>

#include <filesystem>
#include <fstream>

TEST(WorldConfigOpenGLFramePacing, UnpacedPresetPreservesTheOneFrameBound) {
    const IRTest::ScopedTempDir tempDir("world-config-metal-overlap");
    const auto directory = tempDir.path();
    const auto source = directory / "ir_gl_pacing_config.lua";
    const auto preset = directory / "ir_gl_pacing_preset.lua";
    {
        std::ofstream out{source};
        out << "config = {}\n";
    }
    {
        std::ofstream out{preset};
        out << "config = { opengl_frame_pacing = false }\n";
    }
    IREngine::WorldConfig defaults{source.string().c_str()};
    EXPECT_TRUE(defaults["opengl_frame_pacing"].get_boolean());
    IREngine::WorldConfig unpaced{source.string().c_str(), preset.string().c_str()};
    EXPECT_FALSE(unpaced["opengl_frame_pacing"].get_boolean());
    EXPECT_TRUE(unpaced["metal_frame_overlap"].get_boolean());
    EXPECT_EQ(unpaced["max_frames_in_flight"].get_integer(), 1);
}

TEST(WorldConfigMetalOverlap, PresetRestoresBlockingPresentWithoutChangingOtherFields) {
    const IRTest::ScopedTempDir tempDir("world-config-metal-overlap");
    const auto directory = tempDir.path();
    const auto source = directory / "ir_metal_overlap_config.lua";
    const auto preset = directory / "ir_metal_overlap_preset.lua";
    {
        std::ofstream out{source};
        out << "config = { init_window_width = 640 }\n";
    }
    {
        std::ofstream out{preset};
        out << "config = { metal_frame_overlap = false }\n";
    }
    IREngine::WorldConfig overlap{source.string().c_str()};
    EXPECT_TRUE(overlap["metal_frame_overlap"].get_boolean());
    IREngine::WorldConfig blocking{source.string().c_str(), preset.string().c_str()};
    EXPECT_FALSE(blocking["metal_frame_overlap"].get_boolean());
    EXPECT_EQ(blocking["init_window_width"].get_integer(), 640);
}

TEST(WorldConfigMetalOverlap, CpuBoundOverlapIsOffByDefaultAndSetByPresetAlone) {
    const IRTest::ScopedTempDir tempDir("world-config-metal-overlap");
    const auto directory = tempDir.path();
    const auto source = directory / "ir_metal_cpu_bound_overlap_config.lua";
    const auto preset = directory / "ir_metal_cpu_bound_overlap_preset.lua";
    {
        std::ofstream out{source};
        out << "config = { init_window_width = 640 }\n";
    }
    {
        std::ofstream out{preset};
        out << "config = { metal_cpu_bound_overlap = true }\n";
    }
    IREngine::WorldConfig defaults{source.string().c_str()};
    EXPECT_FALSE(defaults["metal_cpu_bound_overlap"].get_boolean());
    IREngine::WorldConfig kept{source.string().c_str(), preset.string().c_str()};
    EXPECT_TRUE(kept["metal_cpu_bound_overlap"].get_boolean());
    EXPECT_TRUE(kept["metal_frame_overlap"].get_boolean());
    EXPECT_EQ(kept["max_frames_in_flight"].get_integer(), 1);
    EXPECT_EQ(kept["init_window_width"].get_integer(), 640);
}

TEST(WorldConfigMetalOverlap, SpinOnlyStartWaitIsOffByDefaultAndSetByPresetAlone) {
    const IRTest::ScopedTempDir tempDir("world-config-metal-overlap");
    const auto directory = tempDir.path();
    const auto source = directory / "ir_metal_start_spin_only_config.lua";
    const auto preset = directory / "ir_metal_start_spin_only_preset.lua";
    {
        std::ofstream out{source};
        out << "config = { init_window_width = 640 }\n";
    }
    {
        std::ofstream out{preset};
        out << "config = { metal_overlap_start_spin_only = true }\n";
    }
    IREngine::WorldConfig defaults{source.string().c_str()};
    EXPECT_FALSE(defaults["metal_overlap_start_spin_only"].get_boolean());
    IREngine::WorldConfig spinning{source.string().c_str(), preset.string().c_str()};
    EXPECT_TRUE(spinning["metal_overlap_start_spin_only"].get_boolean());
    EXPECT_TRUE(spinning["metal_frame_overlap"].get_boolean());
    EXPECT_FALSE(spinning["metal_cpu_bound_overlap"].get_boolean());
    EXPECT_EQ(spinning["init_window_width"].get_integer(), 640);
}

TEST(WorldConfigMetalOverlap, StartSleepSlicesAreOffByDefaultAndSetByPresetAlone) {
    const IRTest::ScopedTempDir tempDir("world-config-metal-overlap");
    const auto directory = tempDir.path();
    const auto source = directory / "ir_metal_start_sleep_slice_config.lua";
    const auto preset = directory / "ir_metal_start_sleep_slice_preset.lua";
    {
        std::ofstream out{source};
        out << "config = { init_window_width = 640 }\n";
    }
    {
        std::ofstream out{preset};
        out << "config = { metal_overlap_start_sleep_slice_ms = 1.0 }\n";
    }
    IREngine::WorldConfig defaults{source.string().c_str()};
    EXPECT_DOUBLE_EQ(defaults["metal_overlap_start_sleep_slice_ms"].get_number(), 0.0);
    IREngine::WorldConfig sliced{source.string().c_str(), preset.string().c_str()};
    EXPECT_DOUBLE_EQ(sliced["metal_overlap_start_sleep_slice_ms"].get_number(), 1.0);
    EXPECT_TRUE(sliced["metal_frame_overlap"].get_boolean());
    EXPECT_FALSE(sliced["metal_overlap_start_spin_only"].get_boolean());
}

TEST(WorldConfigMetalOverlap, GpuDelayInjectionIsOffByDefaultAndSetByPresetAlone) {
    const IRTest::ScopedTempDir tempDir("world-config-metal-overlap");
    const auto directory = tempDir.path();
    const auto source = directory / "ir_metal_gpu_delay_config.lua";
    const auto preset = directory / "ir_metal_gpu_delay_preset.lua";
    {
        std::ofstream out{source};
        out << "config = { init_window_width = 640 }\n";
    }
    {
        std::ofstream out{preset};
        out << "config = { metal_test_gpu_delay_ms = 200.0, "
               "metal_test_gpu_delay_first_frame = 100, "
               "metal_test_gpu_delay_frame_interval = 80 }\n";
    }
    IREngine::WorldConfig defaults{source.string().c_str()};
    EXPECT_DOUBLE_EQ(defaults["metal_test_gpu_delay_ms"].get_number(), 0.0);
    EXPECT_EQ(defaults["metal_test_gpu_delay_first_frame"].get_integer(), 0);
    EXPECT_EQ(defaults["metal_test_gpu_delay_frame_interval"].get_integer(), 0);
    IREngine::WorldConfig delayed{source.string().c_str(), preset.string().c_str()};
    EXPECT_DOUBLE_EQ(delayed["metal_test_gpu_delay_ms"].get_number(), 200.0);
    EXPECT_EQ(delayed["metal_test_gpu_delay_first_frame"].get_integer(), 100);
    EXPECT_EQ(delayed["metal_test_gpu_delay_frame_interval"].get_integer(), 80);
    EXPECT_TRUE(delayed["metal_frame_overlap"].get_boolean());
    EXPECT_EQ(delayed["init_window_width"].get_integer(), 640);
}

TEST(WorldConfigMetalOverlap, LeadModeOverrideIsEmptyByDefaultAndSetByPresetAlone) {
    const IRTest::ScopedTempDir tempDir("world-config-metal-overlap");
    const auto directory = tempDir.path();
    const auto source = directory / "ir_metal_lead_mode_config.lua";
    const auto preset = directory / "ir_metal_lead_mode_preset.lua";
    {
        std::ofstream out{source};
        out << "config = { init_window_width = 640 }\n";
    }
    {
        std::ofstream out{preset};
        out << "config = { metal_overlap_test_lead_mode = \"long\" }\n";
    }
    IREngine::WorldConfig defaults{source.string().c_str()};
    EXPECT_EQ(defaults["metal_overlap_test_lead_mode"].get_string(), "");
    IREngine::WorldConfig pinned{source.string().c_str(), preset.string().c_str()};
    EXPECT_EQ(pinned["metal_overlap_test_lead_mode"].get_string(), "long");
    EXPECT_TRUE(pinned["metal_frame_overlap"].get_boolean());
    EXPECT_FALSE(pinned["metal_overlap_start_spin_only"].get_boolean());
    EXPECT_EQ(pinned["init_window_width"].get_integer(), 640);
}
