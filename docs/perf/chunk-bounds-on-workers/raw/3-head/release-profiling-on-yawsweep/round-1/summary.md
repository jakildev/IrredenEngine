| Measurement | Mean ms | Run min–max ms | One-sided 95% upper bound ms |
|---|---:|---:|---:|
| frame avg | 11.710 | 11.710–11.710 | n/a |
| frame p95 | 12.690 | 12.690–12.690 | n/a |
| frame p99 | 13.200 | 13.200–13.200 | n/a |
| steady frame avg | 11.920 | 11.920–11.920 | n/a |
| steady frame p95 | 12.760 | 12.760–12.760 | n/a |
| steady frame p99 | 13.200 | 13.200–13.200 | n/a |
| frame split INPUT | 0.000 | 0.000–0.000 | n/a |
| frame split UPDATE | 0.014 | 0.014–0.014 | n/a |
| frame split RENDER | 3.037 | 3.037–3.037 | n/a |
| frame split GPU | 10.124 | 10.124–10.124 | n/a |
| frame split Pacing | 0.000 | 0.000–0.000 | n/a |
| frame split Remainder | -1.468 | -1.468–-1.468 | n/a |
| GPU frame commandBufferSpans | 10.124 | 10.124–10.124 | n/a |
| GPU frame envelope | 10.124 | 10.124–10.124 | n/a |
| GPU exclusive stage sum | 34.033 | 34.033–34.033 | n/a |
| GPU bakeSunShadowMap | 0.103 | 0.103–0.103 | n/a |
| GPU buildLightOcclusionGrid | 0.016 | 0.016–0.016 | n/a |
| GPU canvasClear | 0.138 | 0.138–0.138 | n/a |
| GPU cardinalSurfaceFb | 14.564 | 14.564–14.564 | n/a |
| GPU computeLightVolume | 0.261 | 0.261–0.261 | n/a |
| GPU computeSunShadow | 0.030 | 0.030–0.030 | n/a |
| GPU computeVoxelAO | 0.017 | 0.017–0.017 | n/a |
| GPU computeVoxelAoPerAxis | 0.037 | 0.037–0.037 | n/a |
| GPU fbToScreen | 0.029 | 0.029–0.029 | n/a |
| GPU fogToTrixel | 0.016 | 0.016–0.016 | n/a |
| GPU guiToScreen | 0.094 | 0.094–0.094 | n/a |
| GPU lightingOverflow | 0.035 | 0.035–0.035 | n/a |
| GPU lightingToTrixel | 0.014 | 0.014–0.014 | n/a |
| GPU perAxisCellCompact | 0.080 | 0.080–0.080 | n/a |
| GPU perAxisSurfaceFb | 1.925 | 1.925–1.925 | n/a |
| GPU textToTrixel | 0.122 | 0.122–0.122 | n/a |
| GPU trixelToFb | 0.328 | 0.328–0.328 | n/a |
| GPU voxelCardinalElect | 0.715 | 0.715–0.715 | n/a |
| GPU voxelCardinalOcclusion | 1.420 | 1.420–1.420 | n/a |
| GPU voxelCompact | 0.199 | 0.199–0.199 | n/a |
| GPU voxelPerAxisFinalize | 0.558 | 0.558–0.558 | n/a |
| GPU voxelPerAxisOverflow | 2.374 | 2.374–2.374 | n/a |
| GPU voxelPerAxisStore | 0.300 | 0.300–0.300 | n/a |
| GPU voxelStage1 | 6.489 | 6.489–6.489 | n/a |
| GPU voxelStage2 | 0.693 | 0.693–0.693 | n/a |
| GPU voxelSunFaces | 3.477 | 3.477–3.477 | n/a |
| input_to_present mean | 16.971 | 16.971–16.971 | n/a |
| input_to_present p99 | 27.528 | 27.528–27.528 | n/a |
| cursor_to_present mean | 13.583 | 13.583–13.583 | n/a |
| cursor_to_present p99 | 16.065 | 16.065–16.065 | n/a |
| frame_start_to_submit mean | 3.109 | 3.109–3.109 | n/a |
| frame_start_to_submit p99 | 3.798 | 3.798–3.798 | n/a |
| submit_to_present mean | 10.507 | 10.507–10.507 | n/a |
| submit_to_present p99 | 12.782 | 12.782–12.782 | n/a |

| Steady frames pooled over runs | Frames | Mean ms | p95 ms | p99 ms | Max ms |
|---|---:|---:|---:|---:|---:|
| first 75 of each run excluded | 225 | 11.920 | 12.760 | 13.198 | 13.478 |

| Fixed updates per rendered frame | Mean | Run min–max | Max in a frame |
|---|---:|---:|---:|
| update ticks | 0.70 | 0.70–0.70 | 1 |

| Run | Frame GPU supported | Valid / attempted | Invalid | Command buffers | Yaw deg (travel) | Overflow max entries / dropped (frames sampled) |
|---|---|---:|---:|---:|---:|---:|
| 1 | True | 300 / 300 | 0 | 300 | 0.000 (358.800) | 103760 / 0 (296) |

| Run | Input latency end event | Samples / steady frames | Max frames in flight | Efficiency-core starts | Start-core histogram | Clock mapping error ms |
|---|---|---:|---:|---:|---|---:|
| run-1 | gpu-complete | 225 / 225 | 1 | 0.00% (0-3) | 9=69 10=139 11=10 13=7 | 0.0001 |

| Render device counter | Steady per frame, mean over runs | Run min–max | Max in a frame | Run total, mean |
|---|---:|---:|---:|---:|
| bufferPartialWriteAllocations | 0.000 | 0.000–0.000 | 0 | 0.0 |
| bufferPartialWriteAllocatedBytes | 0.000 | 0.000–0.000 | 0 | 0.0 |
| bufferStagedPatches | 42.924 | 42.924–42.924 | 46 | 12878.0 |
| bufferStagedBytes | 353596.071 | 353596.071–353596.071 | 2129116 | 112286976.0 |
| bufferStagedGpuCopies | 42.924 | 42.924–42.924 | 46 | 12878.0 |
| bufferStagedIndexBytes | 0.000 | 0.000–0.000 | 0 | 0.0 |
| bufferFullReplacements | 28.484 | 28.484–28.484 | 35 | 8527.0 |
| bufferMidFrameWaits | 0.000 | 0.000–0.000 | 0 | 0.0 |
| renderPasses | 5.907 | 5.907–5.907 | 6 | 1775.0 |
| draws | 10.907 | 10.907–10.907 | 11 | 3272.0 |
| commandBufferErrors | 0.000 | 0.000–0.000 | 0 | 0.0 |
| skippedFrames | 0.000 | 0.000–0.000 | 0 | 0.0 |

| GPU process allocation peak | Mean MiB | Run min–max MiB |
|---|---:|---:|
| sampled at each frame end | 746.9 | 746.9–746.9 |
