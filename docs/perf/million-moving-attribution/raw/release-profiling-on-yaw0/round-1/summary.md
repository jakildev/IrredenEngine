| Measurement | Mean ms | Run min–max ms | One-sided 95% upper bound ms |
|---|---:|---:|---:|
| frame avg | 11.670 | 11.670–11.670 | n/a |
| frame p95 | 12.010 | 12.010–12.010 | n/a |
| frame p99 | 12.100 | 12.100–12.100 | n/a |
| steady frame avg | 11.690 | 11.690–11.690 | n/a |
| steady frame p95 | 12.010 | 12.010–12.010 | n/a |
| steady frame p99 | 12.100 | 12.100–12.100 | n/a |
| frame split INPUT | 0.000 | 0.000–0.000 | n/a |
| frame split UPDATE | 0.022 | 0.022–0.022 | n/a |
| frame split RENDER | 0.659 | 0.659–0.659 | n/a |
| frame split GPU | 11.183 | 11.183–11.183 | n/a |
| frame split Pacing | 0.000 | 0.000–0.000 | n/a |
| frame split Remainder | -0.189 | -0.189–-0.189 | n/a |
| GPU frame commandBufferSpans | 11.183 | 11.183–11.183 | n/a |
| GPU frame envelope | 11.183 | 11.183–11.183 | n/a |
| GPU exclusive stage sum | 30.340 | 30.340–30.340 | n/a |
| GPU bakeSunShadowMap | 0.123 | 0.123–0.123 | n/a |
| GPU buildLightOcclusionGrid | 0.014 | 0.014–0.014 | n/a |
| GPU canvasClear | 0.126 | 0.126–0.126 | n/a |
| GPU cardinalSurfaceFb | 10.669 | 10.669–10.669 | n/a |
| GPU computeLightVolume | 0.284 | 0.284–0.284 | n/a |
| GPU computeSunShadow | 0.031 | 0.031–0.031 | n/a |
| GPU computeVoxelAO | 0.054 | 0.054–0.054 | n/a |
| GPU fbToScreen | 0.035 | 0.035–0.035 | n/a |
| GPU fogToTrixel | 0.012 | 0.012–0.012 | n/a |
| GPU guiToScreen | 0.103 | 0.103–0.103 | n/a |
| GPU lightingToTrixel | 0.034 | 0.034–0.034 | n/a |
| GPU textToTrixel | 0.121 | 0.121–0.121 | n/a |
| GPU trixelToFb | 8.627 | 8.627–8.627 | n/a |
| GPU voxelCardinalElect | 0.568 | 0.568–0.568 | n/a |
| GPU voxelCardinalOcclusion | 1.177 | 1.177–1.177 | n/a |
| GPU voxelCompact | 0.224 | 0.224–0.224 | n/a |
| GPU voxelStage1 | 4.435 | 4.435–4.435 | n/a |
| GPU voxelStage2 | 0.538 | 0.538–0.538 | n/a |
| GPU voxelSunFaces | 3.164 | 3.164–3.164 | n/a |
| input_to_present mean | 15.484 | 15.484–15.484 | n/a |
| input_to_present p99 | 24.181 | 24.181–24.181 | n/a |
| cursor_to_present mean | 11.981 | 11.981–11.981 | n/a |
| cursor_to_present p99 | 12.640 | 12.640–12.640 | n/a |
| frame_start_to_submit mean | 0.799 | 0.799–0.799 | n/a |
| frame_start_to_submit p99 | 1.243 | 1.243–1.243 | n/a |
| submit_to_present mean | 11.274 | 11.274–11.274 | n/a |
| submit_to_present p99 | 11.965 | 11.965–11.965 | n/a |

| Steady frames pooled over runs | Frames | Mean ms | p95 ms | p99 ms | Max ms |
|---|---:|---:|---:|---:|---:|
| first 75 of each run excluded | 225 | 11.694 | 12.011 | 12.099 | 12.284 |

| Fixed updates per rendered frame | Mean | Run min–max | Max in a frame |
|---|---:|---:|---:|
| update ticks | 0.70 | 0.70–0.70 | 1 |

| Run | Frame GPU supported | Valid / attempted | Invalid | Command buffers | Yaw deg (travel) | Overflow max entries / dropped (frames sampled) |
|---|---|---:|---:|---:|---:|---:|
| 1 | True | 300 / 300 | 0 | 300 | 0.000 (0.000) | 0 / 0 (0) |

| Run | Input latency end event | Samples / steady frames | Max frames in flight | Efficiency-core starts | Start-core histogram | Clock mapping error ms |
|---|---|---:|---:|---:|---|---:|
| run-1 | gpu-complete | 225 / 225 | 1 | 0.00% (0-3) | 4=46 5=52 6=31 7=55 8=41 | 0.0002 |

| Render device counter | Steady per frame, mean over runs | Run min–max | Max in a frame | Run total, mean |
|---|---:|---:|---:|---:|
| bufferPartialWriteAllocations | 0.000 | 0.000–0.000 | 0 | 0.0 |
| bufferPartialWriteAllocatedBytes | 0.000 | 0.000–0.000 | 0 | 0.0 |
| bufferStagedPatches | 6.898 | 6.898–6.898 | 8 | 2043.0 |
| bufferStagedBytes | 1496163.787 | 1496163.787–1496163.787 | 2128572 | 428467116.0 |
| bufferStagedGpuCopies | 6.898 | 6.898–6.898 | 8 | 2043.0 |
| bufferStagedIndexBytes | 0.000 | 0.000–0.000 | 0 | 0.0 |
| bufferFullReplacements | 15.569 | 15.569–15.569 | 19 | 4638.0 |
| bufferMidFrameWaits | 0.000 | 0.000–0.000 | 0 | 0.0 |
| renderPasses | 3.844 | 3.844–3.844 | 4 | 1151.0 |
| draws | 4.000 | 4.000–4.000 | 4 | 1200.0 |
| commandBufferErrors | 0.000 | 0.000–0.000 | 0 | 0.0 |
| skippedFrames | 0.000 | 0.000–0.000 | 0 | 0.0 |

| GPU process allocation peak | Mean MiB | Run min–max MiB |
|---|---:|---:|
| sampled at each frame end | 319.8 | 319.8–319.8 |
