| Measurement | Mean ms | Run min–max ms | One-sided 95% upper bound ms |
|---|---:|---:|---:|
| frame avg | 40.450 | 40.450–40.450 | n/a |
| frame p95 | 59.650 | 59.650–59.650 | n/a |
| frame p99 | 423.190 | 423.190–423.190 | n/a |
| steady frame avg | 31.190 | 31.190–31.190 | n/a |
| steady frame p95 | 37.030 | 37.030–37.030 | n/a |
| steady frame p99 | 42.400 | 42.400–42.400 | n/a |
| frame split INPUT | 0.000 | 0.000–0.000 | n/a |
| frame split UPDATE | 19.511 | 19.511–19.511 | n/a |
| frame split RENDER | 7.085 | 7.085–7.085 | n/a |
| frame split GPU | 8.026 | 8.026–8.026 | n/a |
| frame split Pacing | 0.000 | 0.000–0.000 | n/a |
| frame split Remainder | 5.830 | 5.830–5.830 | n/a |
| GPU frame commandBufferSpans | 8.026 | 8.026–8.026 | n/a |
| GPU frame envelope | 8.026 | 8.026–8.026 | n/a |
| GPU exclusive stage sum | 8.462 | 8.462–8.462 | n/a |
| GPU bakeSunShadowMap | 0.155 | 0.155–0.155 | n/a |
| GPU canvasClear | 0.165 | 0.165–0.165 | n/a |
| GPU computeLightVolume | 0.379 | 0.379–0.379 | n/a |
| GPU computeSunShadow | 0.040 | 0.040–0.040 | n/a |
| GPU computeVoxelAO | 0.016 | 0.016–0.016 | n/a |
| GPU computeVoxelAoPerAxis | 0.049 | 0.049–0.049 | n/a |
| GPU fbToScreen | 0.049 | 0.049–0.049 | n/a |
| GPU fogToTrixel | 0.014 | 0.014–0.014 | n/a |
| GPU guiToScreen | 0.159 | 0.159–0.159 | n/a |
| GPU lightingOverflow | 0.046 | 0.046–0.046 | n/a |
| GPU lightingToTrixel | 0.018 | 0.018–0.018 | n/a |
| GPU perAxisCellCompact | 0.155 | 0.155–0.155 | n/a |
| GPU perAxisSurfaceFb | 0.901 | 0.901–0.901 | n/a |
| GPU textToTrixel | 0.118 | 0.118–0.118 | n/a |
| GPU trixelToFb | 0.345 | 0.345–0.345 | n/a |
| GPU voxelCompact | 0.426 | 0.426–0.426 | n/a |
| GPU voxelPerAxisFinalize | 0.201 | 0.201–0.201 | n/a |
| GPU voxelPerAxisOverflow | 0.863 | 0.863–0.863 | n/a |
| GPU voxelPerAxisStore | 0.206 | 0.206–0.206 | n/a |
| GPU voxelSunFaces | 4.158 | 4.158–4.158 | n/a |
| input_to_present mean | 22.957 | 22.957–22.957 | n/a |
| input_to_present p99 | 26.867 | 26.867–26.867 | n/a |
| cursor_to_present mean | 14.268 | 14.268–14.268 | n/a |
| cursor_to_present p99 | 18.496 | 18.496–18.496 | n/a |
| frame_start_to_submit mean | 22.744 | 22.744–22.744 | n/a |
| frame_start_to_submit p99 | 33.586 | 33.586–33.586 | n/a |
| submit_to_present mean | 8.324 | 8.324–8.324 | n/a |
| submit_to_present p99 | 12.169 | 12.169–12.169 | n/a |

| Steady frames pooled over runs | Frames | Mean ms | p95 ms | p99 ms | Max ms |
|---|---:|---:|---:|---:|---:|
| first 15 of each run excluded | 45 | 31.188 | 37.031 | 42.397 | 42.397 |

| Fixed updates per rendered frame | Mean | Run min–max | Max in a frame |
|---|---:|---:|---:|
| update ticks | 2.10 | 2.10–2.10 | 8 |

| Run | Frame GPU supported | Valid / attempted | Invalid | Command buffers | Yaw deg (travel) | Overflow max entries / dropped (frames sampled) |
|---|---|---:|---:|---:|---:|---:|
| 1 | True | 60 / 60 | 0 | 60 | 45.000 (0.000) | 11230 / 0 (59) |

| Run | Input latency end event | Samples / steady frames | Max frames in flight | Efficiency-core starts | Start-core histogram | Clock mapping error ms |
|---|---|---:|---:|---:|---|---:|
| run-1 | gpu-complete | 45 / 45 | 0 | 0.00% (0-3) | 9=10 10=7 11=12 12=5 13=11 | 0.0004 |

| Render device counter | Steady per frame, mean over runs | Run min–max | Max in a frame | Run total, mean |
|---|---:|---:|---:|---:|
| bufferPartialWriteAllocations | 0.000 | 0.000–0.000 | 3 | 5.0 |
| bufferPartialWriteAllocatedBytes | 0.000 | 0.000–0.000 | 41943040 | 62914560.0 |
| bufferStagedPatches | 41.000 | 41.000–41.000 | 44 | 2463.0 |
| bufferStagedBytes | 11568016.000 | 11568016.000–11568016.000 | 36141272 | 718585512.0 |
| bufferStagedGpuCopies | 41.000 | 41.000–41.000 | 44 | 2463.0 |
| bufferStagedIndexBytes | 2887936.000 | 2887936.000–2887936.000 | 2887936 | 170371048.0 |
| bufferFullReplacements | 28.000 | 28.000–28.000 | 28 | 1679.0 |
| bufferMidFrameWaits | 0.000 | 0.000–0.000 | 0 | 0.0 |
| renderPasses | 6.000 | 6.000–6.000 | 6 | 360.0 |
| draws | 11.000 | 11.000–11.000 | 11 | 660.0 |
| commandBufferErrors | 0.000 | 0.000–0.000 | 0 | 0.0 |
| skippedFrames | 0.000 | 0.000–0.000 | 0 | 0.0 |

| GPU process allocation peak | Mean MiB | Run min–max MiB |
|---|---:|---:|
| sampled at each frame end | 757.4 | 757.4–757.4 |
