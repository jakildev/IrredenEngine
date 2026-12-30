| Measurement | Mean ms | Run min–max ms | One-sided 95% upper bound ms |
|---|---:|---:|---:|
| frame avg | 10.840 | 10.840–10.840 | n/a |
| frame p95 | 12.620 | 12.620–12.620 | n/a |
| frame p99 | 15.030 | 15.030–15.030 | n/a |
| steady frame avg | 11.030 | 11.030–11.030 | n/a |
| steady frame p95 | 12.810 | 12.810–12.810 | n/a |
| steady frame p99 | 15.030 | 15.030–15.030 | n/a |
| frame split INPUT | 0.000 | 0.000–0.000 | n/a |
| frame split UPDATE | 0.040 | 0.040–0.040 | n/a |
| frame split RENDER | 2.989 | 2.989–2.989 | n/a |
| frame split GPU | 9.125 | 9.125–9.125 | n/a |
| frame split Pacing | 0.000 | 0.000–0.000 | n/a |
| frame split Remainder | -1.315 | -1.315–-1.315 | n/a |
| GPU frame commandBufferSpans | 9.125 | 9.125–9.125 | n/a |
| GPU frame envelope | 9.125 | 9.125–9.125 | n/a |
| input_to_present mean | 16.355 | 16.355–16.355 | n/a |
| input_to_present p99 | 30.091 | 30.091–30.091 | n/a |
| cursor_to_present mean | 12.650 | 12.650–12.650 | n/a |
| cursor_to_present p99 | 19.723 | 19.723–19.723 | n/a |
| frame_start_to_submit mean | 3.179 | 3.179–3.179 | n/a |
| frame_start_to_submit p99 | 6.891 | 6.891–6.891 | n/a |
| submit_to_present mean | 9.577 | 9.577–9.577 | n/a |
| submit_to_present p99 | 12.316 | 12.316–12.316 | n/a |

| Steady frames pooled over runs | Frames | Mean ms | p95 ms | p99 ms | Max ms |
|---|---:|---:|---:|---:|---:|
| first 75 of each run excluded | 225 | 11.034 | 12.811 | 15.033 | 15.637 |

| Fixed updates per rendered frame | Mean | Run min–max | Max in a frame |
|---|---:|---:|---:|
| update ticks | 0.70 | 0.70–0.70 | 1 |

| Run | Frame GPU supported | Valid / attempted | Invalid | Command buffers | Yaw deg (travel) | Overflow max entries / dropped (frames sampled) |
|---|---|---:|---:|---:|---:|---:|
| 1 | True | 300 / 300 | 0 | 300 | 0.000 (358.800) | 103760 / 0 (296) |

| Run | Input latency end event | Samples / steady frames | Max frames in flight | Efficiency-core starts | Start-core histogram | Clock mapping error ms |
|---|---|---:|---:|---:|---|---:|
| run-1 | gpu-complete | 225 / 225 | 1 | 100.00% (0-3) | 0=50 1=62 2=53 3=60 | 0.0003 |

| Render device counter | Steady per frame, mean over runs | Run min–max | Max in a frame | Run total, mean |
|---|---:|---:|---:|---:|
| bufferPartialWriteAllocations | 0.000 | 0.000–0.000 | 0 | 0.0 |
| bufferPartialWriteAllocatedBytes | 0.000 | 0.000–0.000 | 0 | 0.0 |
| bufferStagedPatches | 45.053 | 45.053–45.053 | 46 | 13530.0 |
| bufferStagedBytes | 1984504.960 | 1984504.960–1984504.960 | 2129116 | 603833928.0 |
| bufferStagedGpuCopies | 45.053 | 45.053–45.053 | 46 | 13530.0 |
| bufferStagedIndexBytes | 0.000 | 0.000–0.000 | 0 | 0.0 |
| bufferFullReplacements | 31.698 | 31.698–31.698 | 35 | 9531.0 |
| bufferMidFrameWaits | 0.000 | 0.000–0.000 | 0 | 0.0 |
| renderPasses | 4.973 | 4.973–4.973 | 5 | 1492.0 |
| draws | 10.907 | 10.907–10.907 | 11 | 3272.0 |
| commandBufferErrors | 0.000 | 0.000–0.000 | 0 | 0.0 |
| skippedFrames | 0.000 | 0.000–0.000 | 0 | 0.0 |

| GPU process allocation peak | Mean MiB | Run min–max MiB |
|---|---:|---:|
| sampled at each frame end | 746.6 | 746.6–746.6 |
