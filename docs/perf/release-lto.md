# Link-time optimization on the macOS Release build

`IRREDEN_RELEASE_LTO` (root `CMakeLists.txt`, default `OFF`) turns on link-time
optimization for the Release configuration. This page records one trial of it on
macOS and the decision that follows.

Decision: keep off

No graded row read faster, so no preset sets the switch. It stays in the tree so that
a later compiler can be tried with one flag.

## Frame time

`IRPerfGrid`, one million moving voxels at yaw 0. `UPDATE` and `RENDER` are the
engine's own CPU time per frame, which is where link-time optimization could
help. Each value is the mean of five runs in ms, with the lowest and highest run
in brackets.

| Row | `off-1` | `on-1` | `on-2` | `off-2` | Reading |
|---|---:|---:|---:|---:|---|
| `frame split UPDATE` | 3.512 (3.433–3.617) | 3.603 (3.497–3.682) | 3.575 (3.505–3.735) | 3.639 (3.532–3.853) | unmoved |
| `frame split RENDER` | 3.854 (3.820–3.900) | 3.858 (3.835–3.890) | 3.901 (3.838–3.957) | 3.881 (3.846–3.937) | unmoved |
| `steady frame avg` | 14.382 (14.320–14.440) | 14.348 (14.260–14.390) | 14.356 (14.290–14.430) | 14.362 (14.300–14.490) | unmoved |
| `frame split GPU` | 11.096 (10.889–11.369) | 10.998 (10.919–11.107) | 10.969 (10.927–11.057) | 10.994 (10.887–11.142) | unmoved |

A row reads *faster* when every run of both `on` batches is below every run of
both `off` batches, *slower* in the mirrored case, and *unmoved* otherwise. The
switch is adopted when at least one of the first three rows reads faster and
none reads slower. The GPU row is not graded: it should not move.

At this commit the GPU takes longer (11 ms) than the two CPU rows together
(7.5 ms). So `steady frame avg` could not show a small CPU saving, and the two CPU
rows are the ones to read.

```sh
python3 scripts/perf/repeat_profile.py --target IRPerfGrid --build-dir <tree> \
  --quiet-guard --repeats 5 --output docs/perf/release-lto/<batch> -- \
  --no-overlay --pivot-origin --auto-profile 300 \
  --config-preset configs/perf/million-profiling-off.lua --yaw 0
```

- Apple M4 Max, macOS 27.2.1, Metal, Apple clang 21.0.0, CMake 4.3.1, AC power.
- Both trees are Release builds of `8e5296364`. `off` is `build-release`; `on` is
  `build-release-lto`, configured with
  `cmake --preset macos-release -B build-release-lto -DIRREDEN_RELEASE_LTO=ON`.
- All 20 runs are `guarded`. Records: [`off-1`](release-lto/off-1/summary.md),
  [`on-1`](release-lto/on-1/summary.md), [`on-2`](release-lto/on-2/summary.md),
  [`off-2`](release-lto/off-2/summary.md).
- The batches ran in the order of the columns. About 90 minutes passed between
  `off-1` and `on-1`: the first try at `on-1` was discarded because another
  session woke during its first run, and the quiet budget was then spent.

## Build cost

Single readings on a shared host, not taken in a quiet window and not graded.
`CCACHE_DISABLE=1` was set, so no object came from a compiler cache.

| | Off | On |
|---|---:|---:|
| Full build of `IRPerfGrid`, `-j10`, 213 objects | 82.2 s | 77.6 s |
| Rebuild after touching `engine/render/src/render_manager.cpp`, `-j2` | 6.0 s | 15.6 s |
| `IRPerfGrid` executable | 17,482,968 bytes | 6,388,808 bytes |

The full builds start from a configured tree with no objects. Configuring took
46.0 s (off) and 41.3 s (on), most of it fetching dependencies.

The rebuild compiles one object and links. With the switch on, the link also
generates the code for the whole program, so each edit costs about 10 s more.

Every C and C++ file, dependencies included, is compiled with `-flto=thin`. The
only files without it are GLFW's five Objective-C sources.

## Unit tests

`IrredenEngineTest` gives the same result in both trees: 5,563 tests, 7 skipped
and the same 95 failed. None of the failures comes from the switch. Release
compiles the asserts and log macros out, and the failing tests that were read
expect one of them. `NativeTextTest.ReplaceRejectsUnknownFontAndChangedStrikeCount`
reads past an array once its assert is gone; it ends in a bus error in the `off`
tree and in a plain failure in the `on` tree.

<details>
<summary>The 95 tests that fail in both trees</summary>

- `ActionRegistryTest`: `RowMutatorsRejectAnIdThatNamesNoRow`
- `AudioCaptureArmDeadlineTest`: `ArmWhileAnEarlierCallIsPendingFailsWithoutTouchingTheBackend`, `StartCaptureGivesUpOnAHeldOpen`, `StartCaptureGivesUpOnAHeldStartAndDeliversNothingLate`
- `AudioCaptureBackendTest`: `NullBackendAsserts`
- `AudioCaptureRoomyArmDeadlineTest`: `StartStreamInGivesUpOnAHeldStartAndClosesTheStream`
- `AudioCaptureTeardownDeadlineTest`: `StopCaptureGivesUpOnAHeldClose`, `StopStreamInGivesUpOnAHeldStop`
- `AudioCaptureTest`: `BackendReportedRateControlsCaptureRateAndLatency`, `OpenErrorReturnsFalseAndNamesDeviceRateAndBackendText`, `StartErrorReturnsFalseAndStreamStaysOpenNotRunning`, `StopErrorLogsBackendTextAndStreamStaysRunning`, `SuccessOpensStartsAndDeliversSamples`, `UnlistedRateUsesNearestListedRateAndWarnsOnce`
- `AudioMonitorTest`: `EnablingWithoutAnOutputWarnsPerRequestAndRemainsFalse`, `IndependentStreamsPreserveRecorderSamplesAndToggleWithoutBackendCalls`
- `AudioStartupTest`: `HeldDeviceQueryDoesNotBlockConstructionOrDestruction`
- `CanvasPart`: `AttachingAnEntityToItselfFiresTheGuard`
- `ChunkHeader`: `RejectsWrongLengthTag`
- `CollisionContactTraceNamedCase`: `MovingAListenerAfterTheBuildAsserts`
- `CreateSystemValidatorTest`: `CatchAllWithRelationParamsFatalsAtRegistration`, `RelationFormParallelForFatalsAtRegistration`
- `DefaultBindingManifestTest`: `PresentationRejectsAnExistingEscapeBinding`
- `EntityAccessorAllocation`: `MissingComponentAccessorsKeepDebugContracts`
- `FieldChunkPersistenceTest`: `AuxiliaryPayloadValidationInstallsNothingOnFault`, `MalformedFilesFailSoftWithAWarning`
- `FogRevealEvalShapeAdoptTest`: `SynchronousGovernanceRejectsAnotherCanvas`
- `FogRevealEvalTest`: `CardinalColumnPointLandsInsideTheDrawnCell`, `CeilingSlotsResetWithTheSourceAndRefuseUnregisteredSlots`
- `FogWorldFieldDecayTest`: `FutureTimestampReadsTheRegionAsEmpty`
- `FrameSystemTest`: `MultiSystemGroupRejected`, `ReplaceSystemBodyRejected`
- `HoverHelpTest`: `ClearRejectsUnknownEntity`, `ProbeTargetRejectsUnknownEntity`
- `IREntityTest`: `DestroyEntityOnDeadIdAssertsAndFiresNoHooks`, `GetComponentOnDeadIdAssertsInsteadOfDerefingNull`, `SetParentAssertsOnCycle`
- `IRModifierQuatPushTest`: `AddOnQuatFieldAssertsAndSkips`, `ClampMaxOnQuatFieldAssertsAndSkips`, `ClampMinOnQuatFieldAssertsAndSkips`
- `KeyValueStore`: `MissingFileIsRecoverable`, `UnreadableStorePathStillLogsAtError`
- `LodTierLua`: `OverrideCtorRejectsOutOfRangeTier`
- `LuaCanvasDrawBindingsTest`: `VoxelRunLayoutRefusesBadShapes`
- `LuaCommandTest`: `RegisterSuiteSkipsMalformedOmitEntries`
- `LuaRenderBindingsTest`: `GlitchSubjectSetterAssertsOnAnInvalidSubject`, `SunDirectionAcceptsZeroAndNegativeZPastTheBindingCheck`
- `LuaSceneMachineTest`: `SceneApplyCannotShareAParallelGroup`
- `LuaSettingsTest`: `CallbackErrorsAreLoggedAndDoNotBlockOtherSettings`
- `LuaTextFont`: `CppSetDefaultRejectsAnUnloadedFontAndANonPositiveSize`
- `MidiNoteSpacingGroupTest`: `TheContactTriggerCannotShareTheSpacingSystemsGroup`, `ThePeriodicTriggerCannotShareTheSpacingSystemsGroup`
- `ModifierDirectRef`: `PushFrameLocalQuatAddKindFiresAssertAndNoOps`, `PushOneFrameQuatClampMinKindFiresAssertAndNoOps`
- `NativeTextTest`: `QueueingAGlyphMissingFromTheAtlasAsserts`, `ReplaceRejectsQueuedDirectAndFallbackReferencesUntilFrameReset`, `ReplaceRejectsUnknownFontAndChangedStrikeCount`
- `OutlineFont`: `ReplaceRejectsOutlineFamiliesBeforeTheyGrowStrikes`
- `PickingGridRay`: `RejectsADirectionThatIsNotUnitOnEveryAxis`
- `PipelineGroupsListAnchorTest`: `MissingAnchorAsserts`
- `PipelineGroupsValidatorTest`: `AppendDuplicateSystemAsserts`, `ConflictingWriteGroupRejected`, `InsertWithMissingAnchorAsserts`, `InsertWithNoPipelineForEventAsserts`, `ParallelForInMultiGroupRejected`
- `PipelineSuite`: `CreationOwnedPresentationRequiresInputWidgetSystems`, `CreationOwnedPresentationRequiresRenderWidgetSystems`, `NameOutsideTheTableAsserts`, `OmittedProviderAsserts`, `UnlitWorldRejectsNamesOutsideItsTable`
- `PositionUploadTest`: `FramebufferEntityIdsAllocateLazilyAndClearIndependently`, `SparseRangesRequireSortedDisjointOffsetsOnEveryBackend`
- `PostEffectsStateTest`: `SetStateStoresAValidCandidateAndAssertsOnAnInvalidOne`
- `PrefabSystemProbeTest`: `PerfStatsOverlayRegistrationRequiresMainThread`, `SettingsMenuRegistrationRequiresMainThread`
- `RebuildDetachedVoxelsGuardTest`: `CornerSetInReVoxelizePoolFiresTheGuard`, `GroundSetInReVoxelizePoolFiresTheGuard`
- `RunVerdictTest`: `EmptyFailureReasonAndCheckNameAreRejected`
- `SaveSerializers`: `TextStyleRejectsNonpositiveNativeSize`
- `SunDirectionConvention`: `PositiveZIsRejected`
- `SystemCadenceTest`: `ClassCadenceChangeRephasesFromLastDueTick`, `ClassedSystemRestrictionsAssert`, `JoinToSecondEventWhileLiveInFirstAsserts`, `RowWithClassZeroAndANonzeroTagAsserts`, `RowWithTwoClassTagsAsserts`, `TimingHelpersRejectAnOutOfRangeClass`
- `TextScale`: `StrikeSizesAreTheStrikesTheScaleDividesWhole`
- `TrixelGlitchMathTest`: `SwappingAbsentGlitchImagesAsserts`
- `UndoHistoryTest`: `FacadeRequiresRegistrationBeforeUse`
- `VideoAudioLevelLogTest`: `LogsTheMeteredWindowTheInputReports`
- `VoxelCullAccumulator`: `RejectsMoreWinnersThanAdmittedCandidates`
- `VoxelPoolCellGroups`: `GroupPastThePoolFiresTheGuard`, `PostingOneSpanTwiceFiresTheGuard`
- `VoxelSetSerialize`: `OutOfRangeLodBandFailsTheWrite`
- `WorldConfigWindowModeTest`: `RejectsASpellingOutsideTheSet`

</details>

## Not measured

Linux and Windows have the option and no reading. Their Release presets do not
set it.

Profile-guided optimization is not proposed as the next trial, because the switch stays off.
