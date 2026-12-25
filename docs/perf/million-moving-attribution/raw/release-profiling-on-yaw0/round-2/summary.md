| Measurement | Mean ms | Run min–max ms | One-sided 95% upper bound ms |
|---|---:|---:|---:|
| frame avg | 11.440 | 11.440–11.440 | n/a |
| frame p95 | 11.650 | 11.650–11.650 | n/a |
| frame p99 | 11.880 | 11.880–11.880 | n/a |
| steady frame avg | 11.480 | 11.480–11.480 | n/a |
| steady frame p95 | 11.650 | 11.650–11.650 | n/a |
| steady frame p99 | 11.870 | 11.870–11.870 | n/a |
| frame split INPUT | 0.000 | 0.000–0.000 | n/a |
| frame split UPDATE | 0.021 | 0.021–0.021 | n/a |
| frame split RENDER | 0.679 | 0.679–0.679 | n/a |
| frame split GPU | 11.009 | 11.009–11.009 | n/a |
| frame split Pacing | 0.000 | 0.000–0.000 | n/a |
| frame split Remainder | -0.266 | -0.266–-0.266 | n/a |
| GPU frame commandBufferSpans | 11.009 | 11.009–11.009 | n/a |
| GPU frame envelope | 11.009 | 11.009–11.009 | n/a |
| GPU exclusive stage sum | 29.356 | 29.356–29.356 | n/a |
| GPU bakeSunShadowMap | 0.121 | 0.121–0.121 | n/a |
| GPU buildLightOcclusionGrid | 0.014 | 0.014–0.014 | n/a |
| GPU canvasClear | 0.113 | 0.113–0.113 | n/a |
| GPU cardinalSurfaceFb | 10.487 | 10.487–10.487 | n/a |
| GPU computeLightVolume | 0.278 | 0.278–0.278 | n/a |
| GPU computeSunShadow | 0.033 | 0.033–0.033 | n/a |
| GPU computeVoxelAO | 0.052 | 0.052–0.052 | n/a |
| GPU fbToScreen | 0.030 | 0.030–0.030 | n/a |
| GPU fogToTrixel | 0.012 | 0.012–0.012 | n/a |
| GPU guiToScreen | 0.095 | 0.095–0.095 | n/a |
| GPU lightingToTrixel | 0.032 | 0.032–0.032 | n/a |
| GPU textToTrixel | 0.156 | 0.156–0.156 | n/a |
| GPU trixelToFb | 7.932 | 7.932–7.932 | n/a |
| GPU voxelCardinalElect | 0.552 | 0.552–0.552 | n/a |
| GPU voxelCardinalOcclusion | 1.163 | 1.163–1.163 | n/a |
| GPU voxelCompact | 0.241 | 0.241–0.241 | n/a |
| GPU voxelStage1 | 4.379 | 4.379–4.379 | n/a |
| GPU voxelStage2 | 0.515 | 0.515–0.515 | n/a |
| GPU voxelSunFaces | 3.150 | 3.150–3.150 | n/a |
| input_to_present mean | 15.417 | 15.417–15.417 | n/a |
| input_to_present p99 | 23.841 | 23.841–23.841 | n/a |
| cursor_to_present mean | 11.822 | 11.822–11.822 | n/a |
| cursor_to_present p99 | 12.441 | 12.441–12.441 | n/a |
| frame_start_to_submit mean | 0.795 | 0.795–0.795 | n/a |
| frame_start_to_submit p99 | 1.167 | 1.167–1.167 | n/a |
| submit_to_present mean | 11.109 | 11.109–11.109 | n/a |
| submit_to_present p99 | 11.670 | 11.670–11.670 | n/a |

| Steady frames pooled over runs | Frames | Mean ms | p95 ms | p99 ms | Max ms |
|---|---:|---:|---:|---:|---:|
| first 75 of each run excluded | 225 | 11.478 | 11.654 | 11.874 | 12.057 |

| Fixed updates per rendered frame | Mean | Run min–max | Max in a frame |
|---|---:|---:|---:|
| update ticks | 0.70 | 0.70–0.70 | 1 |

| Run | Frame GPU supported | Valid / attempted | Invalid | Command buffers | Yaw deg (travel) | Overflow max entries / dropped (frames sampled) |
|---|---|---:|---:|---:|---:|---:|
| 1 | True | 300 / 300 | 0 | 300 | 0.000 (0.000) | 0 / 0 (0) |

| Run | Input latency end event | Samples / steady frames | Max frames in flight | Efficiency-core starts | Start-core histogram | Clock mapping error ms |
|---|---|---:|---:|---:|---|---:|
| run-1 | gpu-complete | 225 / 225 | 1 | 0.00% (0-3) | 4=45 5=44 6=51 7=41 8=44 | 0.0001 |

| Render device counter | Steady per frame, mean over runs | Run min–max | Max in a frame | Run total, mean |
|---|---:|---:|---:|---:|
| bufferPartialWriteAllocations | 0.000 | 0.000–0.000 | 0 | 0.0 |
| bufferPartialWriteAllocatedBytes | 0.000 | 0.000–0.000 | 0 | 0.0 |
| bufferStagedPatches | 7.738 | 7.738–7.738 | 8 | 2321.0 |
| bufferStagedBytes | 2069383.004 | 2069383.004–2069383.004 | 2128572 | 622875604.0 |
| bufferStagedGpuCopies | 7.738 | 7.738–7.738 | 8 | 2321.0 |
| bufferStagedIndexBytes | 0.000 | 0.000–0.000 | 0 | 0.0 |
| bufferFullReplacements | 16.667 | 16.667–16.667 | 19 | 4999.0 |
| bufferMidFrameWaits | 0.000 | 0.000–0.000 | 0 | 0.0 |
| renderPasses | 3.898 | 3.898–3.898 | 4 | 1167.0 |
| draws | 4.000 | 4.000–4.000 | 4 | 1200.0 |
| commandBufferErrors | 0.000 | 0.000–0.000 | 0 | 0.0 |
| skippedFrames | 0.000 | 0.000–0.000 | 0 | 0.0 |

| GPU process allocation peak | Mean MiB | Run min–max MiB |
|---|---:|---:|
| sampled at each frame end | 319.8 | 319.8–319.8 |
