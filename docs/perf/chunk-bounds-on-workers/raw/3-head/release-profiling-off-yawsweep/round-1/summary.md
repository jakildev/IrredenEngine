| Measurement | Mean ms | Run min–max ms | One-sided 95% upper bound ms |
|---|---:|---:|---:|
| frame avg | 10.250 | 10.250–10.250 | n/a |
| frame p95 | 11.570 | 11.570–11.570 | n/a |
| frame p99 | 11.870 | 11.870–11.870 | n/a |
| steady frame avg | 10.470 | 10.470–10.470 | n/a |
| steady frame p95 | 11.570 | 11.570–11.570 | n/a |
| steady frame p99 | 11.870 | 11.870–11.870 | n/a |
| frame split INPUT | 0.000 | 0.000–0.000 | n/a |
| frame split UPDATE | 0.012 | 0.012–0.012 | n/a |
| frame split RENDER | 2.801 | 2.801–2.801 | n/a |
| frame split GPU | 8.768 | 8.768–8.768 | n/a |
| frame split Pacing | 0.000 | 0.000–0.000 | n/a |
| frame split Remainder | -1.329 | -1.329–-1.329 | n/a |
| GPU frame commandBufferSpans | 8.768 | 8.768–8.768 | n/a |
| GPU frame envelope | 8.768 | 8.768–8.768 | n/a |
| input_to_present mean | 15.898 | 15.898–15.898 | n/a |
| input_to_present p99 | 25.120 | 25.120–25.120 | n/a |
| cursor_to_present mean | 12.013 | 12.013–12.013 | n/a |
| cursor_to_present p99 | 15.393 | 15.393–15.393 | n/a |
| frame_start_to_submit mean | 2.896 | 2.896–2.896 | n/a |
| frame_start_to_submit p99 | 5.210 | 5.210–5.210 | n/a |
| submit_to_present mean | 9.143 | 9.143–9.143 | n/a |
| submit_to_present p99 | 11.632 | 11.632–11.632 | n/a |

| Steady frames pooled over runs | Frames | Mean ms | p95 ms | p99 ms | Max ms |
|---|---:|---:|---:|---:|---:|
| first 75 of each run excluded | 225 | 10.466 | 11.573 | 11.866 | 13.605 |

| Fixed updates per rendered frame | Mean | Run min–max | Max in a frame |
|---|---:|---:|---:|
| update ticks | 0.60 | 0.60–0.60 | 1 |

| Run | Frame GPU supported | Valid / attempted | Invalid | Command buffers | Yaw deg (travel) | Overflow max entries / dropped (frames sampled) |
|---|---|---:|---:|---:|---:|---:|
| 1 | True | 300 / 300 | 0 | 300 | 0.000 (358.800) | 103760 / 0 (296) |

| Run | Input latency end event | Samples / steady frames | Max frames in flight | Efficiency-core starts | Start-core histogram | Clock mapping error ms |
|---|---|---:|---:|---:|---|---:|
| run-1 | gpu-complete | 225 / 225 | 1 | 0.00% (0-3) | 9=124 10=54 11=30 13=17 | 0.0002 |

| Render device counter | Steady per frame, mean over runs | Run min–max | Max in a frame | Run total, mean |
|---|---:|---:|---:|---:|
| bufferPartialWriteAllocations | 0.000 | 0.000–0.000 | 0 | 0.0 |
| bufferPartialWriteAllocatedBytes | 0.000 | 0.000–0.000 | 0 | 0.0 |
| bufferStagedPatches | 43.000 | 43.000–43.000 | 46 | 12875.0 |
| bufferStagedBytes | 409867.840 | 409867.840–409867.840 | 2129116 | 103976444.0 |
| bufferStagedGpuCopies | 43.000 | 43.000–43.000 | 46 | 12875.0 |
| bufferStagedIndexBytes | 0.000 | 0.000–0.000 | 0 | 0.0 |
| bufferFullReplacements | 28.578 | 28.578–28.578 | 35 | 8535.0 |
| bufferMidFrameWaits | 0.000 | 0.000–0.000 | 0 | 0.0 |
| renderPasses | 4.973 | 4.973–4.973 | 5 | 1492.0 |
| draws | 10.907 | 10.907–10.907 | 11 | 3272.0 |
| commandBufferErrors | 0.000 | 0.000–0.000 | 0 | 0.0 |
| skippedFrames | 0.000 | 0.000–0.000 | 0 | 0.0 |

| GPU process allocation peak | Mean MiB | Run min–max MiB |
|---|---:|---:|
| sampled at each frame end | 746.6 | 746.6–746.6 |
