| Measurement | Mean ms | Run min–max ms | One-sided 95% upper bound ms |
|---|---:|---:|---:|
| frame avg | 8.480 | 8.480–8.480 | n/a |
| frame p95 | 8.850 | 8.850–8.850 | n/a |
| frame p99 | 9.240 | 9.240–9.240 | n/a |
| steady frame avg | 8.490 | 8.490–8.490 | n/a |
| steady frame p95 | 8.810 | 8.810–8.810 | n/a |
| steady frame p99 | 9.240 | 9.240–9.240 | n/a |
| frame split INPUT | 0.000 | 0.000–0.000 | n/a |
| frame split UPDATE | 0.014 | 0.014–0.014 | n/a |
| frame split RENDER | 0.878 | 0.878–0.878 | n/a |
| frame split GPU | 7.937 | 7.937–7.937 | n/a |
| frame split Pacing | 0.524 | 0.524–0.524 | n/a |
| frame split Remainder | -0.875 | -0.875–-0.875 | n/a |
| GPU frame commandBufferSpans | 7.937 | 7.937–7.937 | n/a |
| GPU frame envelope | 7.937 | 7.937–7.937 | n/a |
| input_to_present mean | 13.119 | 13.119–13.119 | n/a |
| input_to_present p99 | 18.521 | 18.521–18.521 | n/a |
| cursor_to_present mean | 8.950 | 8.950–8.950 | n/a |
| cursor_to_present p99 | 10.070 | 10.070–10.070 | n/a |
| frame_start_to_submit mean | 0.984 | 0.984–0.984 | n/a |
| frame_start_to_submit p99 | 1.676 | 1.676–1.676 | n/a |
| submit_to_present mean | 8.013 | 8.013–8.013 | n/a |
| submit_to_present p99 | 9.100 | 9.100–9.100 | n/a |

| Steady frames pooled over runs | Frames | Mean ms | p95 ms | p99 ms | Max ms |
|---|---:|---:|---:|---:|---:|
| first 75 of each run excluded | 225 | 8.493 | 8.810 | 9.236 | 9.709 |

| Fixed updates per rendered frame | Mean | Run min–max | Max in a frame |
|---|---:|---:|---:|
| update ticks | 0.50 | 0.50–0.50 | 1 |

| Run | Frame GPU supported | Valid / attempted | Invalid | Command buffers | Yaw deg (travel) | Overflow max entries / dropped (frames sampled) |
|---|---|---:|---:|---:|---:|---:|
| 1 | True | 300 / 300 | 0 | 300 | 45.000 (0.000) | 51719 / 0 (301) |

| Run | Input latency end event | Samples / steady frames | Max frames in flight | Efficiency-core starts | Start-core histogram | Clock mapping error ms |
|---|---|---:|---:|---:|---|---:|
| run-1 | gpu-complete | 225 / 225 | 1 | 0.00% (0-3) | 4=45 5=40 6=52 7=43 8=44 11=1 | 0.0001 |

| Render device counter | Steady per frame, mean over runs | Run min–max | Max in a frame | Run total, mean |
|---|---:|---:|---:|---:|
| bufferPartialWriteAllocations | 0.000 | 0.000–0.000 | 0 | 0.0 |
| bufferPartialWriteAllocatedBytes | 0.000 | 0.000–0.000 | 0 | 0.0 |
| bufferStagedPatches | 45.262 | 45.262–45.262 | 46 | 13581.0 |
| bufferStagedBytes | 1750312.764 | 1750312.764–1750312.764 | 2129116 | 525818932.0 |
| bufferStagedGpuCopies | 45.262 | 45.262–45.262 | 46 | 13581.0 |
| bufferStagedIndexBytes | 0.000 | 0.000–0.000 | 0 | 0.0 |
| bufferFullReplacements | 31.671 | 31.671–31.671 | 35 | 9521.0 |
| bufferMidFrameWaits | 0.000 | 0.000–0.000 | 0 | 0.0 |
| renderPasses | 5.000 | 5.000–5.000 | 5 | 1500.0 |
| draws | 11.000 | 11.000–11.000 | 11 | 3300.0 |
| commandBufferErrors | 0.000 | 0.000–0.000 | 0 | 0.0 |
| skippedFrames | 0.000 | 0.000–0.000 | 0 | 0.0 |

| GPU process allocation peak | Mean MiB | Run min–max MiB |
|---|---:|---:|
| sampled at each frame end | 741.2 | 741.2–741.2 |
