| Measurement | Mean ms | Run min–max ms | One-sided 95% upper bound ms |
|---|---:|---:|---:|
| frame avg | 11.570 | 11.570–11.570 | n/a |
| frame p95 | 11.850 | 11.850–11.850 | n/a |
| frame p99 | 11.990 | 11.990–11.990 | n/a |
| steady frame avg | 11.620 | 11.620–11.620 | n/a |
| steady frame p95 | 11.870 | 11.870–11.870 | n/a |
| steady frame p99 | 11.990 | 11.990–11.990 | n/a |
| frame split INPUT | 0.000 | 0.000–0.000 | n/a |
| frame split UPDATE | 0.011 | 0.011–0.011 | n/a |
| frame split RENDER | 0.476 | 0.476–0.476 | n/a |
| frame split GPU | 11.095 | 11.095–11.095 | n/a |
| frame split Pacing | 0.000 | 0.000–0.000 | n/a |
| frame split Remainder | -0.013 | -0.013–-0.013 | n/a |
| GPU frame commandBufferSpans | 11.095 | 11.095–11.095 | n/a |
| GPU frame envelope | 11.095 | 11.095–11.095 | n/a |
| GPU exclusive stage sum | 30.197 | 30.197–30.197 | n/a |
| GPU bakeSunShadowMap | 0.116 | 0.116–0.116 | n/a |
| GPU buildLightOcclusionGrid | 0.013 | 0.013–0.013 | n/a |
| GPU canvasClear | 0.134 | 0.134–0.134 | n/a |
| GPU cardinalSurfaceFb | 10.565 | 10.565–10.565 | n/a |
| GPU computeLightVolume | 0.281 | 0.281–0.281 | n/a |
| GPU computeSunShadow | 0.035 | 0.035–0.035 | n/a |
| GPU computeVoxelAO | 0.052 | 0.052–0.052 | n/a |
| GPU fbToScreen | 0.035 | 0.035–0.035 | n/a |
| GPU fogToTrixel | 0.012 | 0.012–0.012 | n/a |
| GPU guiToScreen | 0.096 | 0.096–0.096 | n/a |
| GPU lightingToTrixel | 0.031 | 0.031–0.031 | n/a |
| GPU textToTrixel | 0.115 | 0.115–0.115 | n/a |
| GPU trixelToFb | 8.664 | 8.664–8.664 | n/a |
| GPU voxelCardinalElect | 0.560 | 0.560–0.560 | n/a |
| GPU voxelCardinalOcclusion | 1.174 | 1.174–1.174 | n/a |
| GPU voxelCompact | 0.215 | 0.215–0.215 | n/a |
| GPU voxelStage1 | 4.419 | 4.419–4.419 | n/a |
| GPU voxelStage2 | 0.522 | 0.522–0.522 | n/a |
| GPU voxelSunFaces | 3.159 | 3.159–3.159 | n/a |
| input_to_present mean | 15.187 | 15.187–15.187 | n/a |
| input_to_present p99 | 23.737 | 23.737–23.737 | n/a |
| cursor_to_present mean | 11.676 | 11.676–11.676 | n/a |
| cursor_to_present p99 | 12.310 | 12.310–12.310 | n/a |
| frame_start_to_submit mean | 0.603 | 0.603–0.603 | n/a |
| frame_start_to_submit p99 | 1.215 | 1.215–1.215 | n/a |
| submit_to_present mean | 11.163 | 11.163–11.163 | n/a |
| submit_to_present p99 | 11.505 | 11.505–11.505 | n/a |

| Steady frames pooled over runs | Frames | Mean ms | p95 ms | p99 ms | Max ms |
|---|---:|---:|---:|---:|---:|
| first 75 of each run excluded | 225 | 11.621 | 11.866 | 11.993 | 12.415 |

| Fixed updates per rendered frame | Mean | Run min–max | Max in a frame |
|---|---:|---:|---:|
| update ticks | 0.70 | 0.70–0.70 | 1 |

| Run | Frame GPU supported | Valid / attempted | Invalid | Command buffers | Yaw deg (travel) | Overflow max entries / dropped (frames sampled) |
|---|---|---:|---:|---:|---:|---:|
| 1 | True | 300 / 300 | 0 | 300 | 0.000 (0.000) | 0 / 0 (0) |

| Run | Input latency end event | Samples / steady frames | Max frames in flight | Efficiency-core starts | Start-core histogram | Clock mapping error ms |
|---|---|---:|---:|---:|---|---:|
| run-1 | gpu-complete | 225 / 225 | 1 | 0.00% (0-3) | 9=76 10=94 11=14 12=33 13=8 | 0.0001 |

| Render device counter | Steady per frame, mean over runs | Run min–max | Max in a frame | Run total, mean |
|---|---:|---:|---:|---:|
| bufferPartialWriteAllocations | 0.000 | 0.000–0.000 | 0 | 0.0 |
| bufferPartialWriteAllocatedBytes | 0.000 | 0.000–0.000 | 0 | 0.0 |
| bufferStagedPatches | 6.013 | 6.013–6.013 | 8 | 1805.0 |
| bufferStagedBytes | 766158.862 | 766158.862–766158.862 | 2128572 | 230551924.0 |
| bufferStagedGpuCopies | 6.013 | 6.013–6.013 | 8 | 1805.0 |
| bufferStagedIndexBytes | 0.000 | 0.000–0.000 | 0 | 0.0 |
| bufferFullReplacements | 14.507 | 14.507–14.507 | 19 | 4360.0 |
| bufferMidFrameWaits | 0.000 | 0.000–0.000 | 0 | 0.0 |
| renderPasses | 3.884 | 3.884–3.884 | 4 | 1163.0 |
| draws | 4.000 | 4.000–4.000 | 4 | 1200.0 |
| commandBufferErrors | 0.000 | 0.000–0.000 | 0 | 0.0 |
| skippedFrames | 0.000 | 0.000–0.000 | 0 | 0.0 |

| GPU process allocation peak | Mean MiB | Run min–max MiB |
|---|---:|---:|
| sampled at each frame end | 319.8 | 319.8–319.8 |
