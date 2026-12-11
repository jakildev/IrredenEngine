| Measurement | Mean ms | Run min–max ms | One-sided 95% upper bound ms |
|---|---:|---:|---:|
| frame avg | 10.170 | 10.170–10.170 | n/a |
| frame p95 | 10.800 | 10.800–10.800 | n/a |
| frame p99 | 17.460 | 17.460–17.460 | n/a |
| steady frame avg | 9.800 | 9.800–9.800 | n/a |
| steady frame p95 | 10.800 | 10.800–10.800 | n/a |
| steady frame p99 | 11.090 | 11.090–11.090 | n/a |
| frame split INPUT | 0.001 | 0.001–0.001 | n/a |
| frame split UPDATE | 4.238 | 4.238–4.238 | n/a |
| frame split RENDER | 3.512 | 3.512–3.512 | n/a |
| frame split GPU | 3.712 | 3.712–3.712 | n/a |
| frame split Pacing | 1.874 | 1.874–1.874 | n/a |
| frame split Remainder | -3.163 | -3.163–-3.163 | n/a |
| GPU frame commandBufferSpans | 3.712 | 3.712–3.712 | n/a |
| GPU frame envelope | 3.712 | 3.712–3.712 | n/a |
| input_to_present mean | 16.190 | 16.190–16.190 | n/a |
| input_to_present p99 | 20.872 | 20.872–20.872 | n/a |
| cursor_to_present mean | 7.816 | 7.816–7.816 | n/a |
| cursor_to_present p99 | 10.346 | 10.346–10.346 | n/a |
| frame_start_to_submit mean | 7.871 | 7.871–7.871 | n/a |
| frame_start_to_submit p99 | 11.052 | 11.052–11.052 | n/a |
| submit_to_present mean | 4.032 | 4.032–4.032 | n/a |
| submit_to_present p99 | 5.200 | 5.200–5.200 | n/a |

| Steady frames pooled over runs | Frames | Mean ms | p95 ms | p99 ms | Max ms |
|---|---:|---:|---:|---:|---:|
| first 75 of each run excluded | 225 | 9.799 | 10.804 | 11.094 | 11.240 |

| Fixed updates per rendered frame | Mean | Run min–max | Max in a frame |
|---|---:|---:|---:|
| update ticks | 0.60 | 0.60–0.60 | 5 |

| Run | Frame GPU supported | Valid / attempted | Invalid | Command buffers | Yaw deg (travel) | Overflow max entries / dropped (frames sampled) |
|---|---|---:|---:|---:|---:|---:|
| 1 | True | 300 / 300 | 0 | 300 | 0.000 (0.000) | 0 / 0 (0) |

| Run | Input latency end event | Samples / steady frames | Max frames in flight | Clock mapping error ms |
|---|---|---:|---:|---:|
| run-1 | gpu-complete | 225 / 225 | 1 | 0.0003 |

| Render device counter | Steady per frame, mean over runs | Run min–max | Max in a frame | Run total, mean |
|---|---:|---:|---:|---:|
| bufferPartialWriteAllocations | 0.000 | 0.000–0.000 | 1 | 1.0 |
| bufferPartialWriteAllocatedBytes | 0.000 | 0.000–0.000 | 4194304 | 4194304.0 |
| bufferStagedPatches | 4.827 | 4.827–4.827 | 6 | 1442.0 |
| bufferStagedBytes | 866977.440 | 866977.440–866977.440 | 2097316 | 253801728.0 |
| bufferFullReplacements | 17.849 | 17.849–17.849 | 22 | 5292.0 |
| bufferMidFrameWaits | 0.000 | 0.000–0.000 | 0 | 0.0 |
| renderPasses | 3.000 | 3.000–3.000 | 3 | 900.0 |
| draws | 4.000 | 4.000–4.000 | 4 | 1200.0 |
| commandBufferErrors | 0.000 | 0.000–0.000 | 0 | 0.0 |
| skippedFrames | 0.000 | 0.000–0.000 | 0 | 0.0 |

| GPU process allocation peak | Mean MiB | Run min–max MiB |
|---|---:|---:|
| sampled at each frame end | 219.9 | 219.9–219.9 |
