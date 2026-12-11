| Measurement | Mean ms | Run min–max ms | One-sided 95% upper bound ms |
|---|---:|---:|---:|
| frame avg | 12.680 | 12.680–12.680 | n/a |
| frame p95 | 18.350 | 18.350–18.350 | n/a |
| frame p99 | 32.560 | 32.560–32.560 | n/a |
| steady frame avg | 11.770 | 11.770–11.770 | n/a |
| steady frame p95 | 14.770 | 14.770–14.770 | n/a |
| steady frame p99 | 19.100 | 19.100–19.100 | n/a |
| frame split INPUT | 0.001 | 0.001–0.001 | n/a |
| frame split UPDATE | 5.407 | 5.407–5.407 | n/a |
| frame split RENDER | 3.547 | 3.547–3.547 | n/a |
| frame split GPU | 2.888 | 2.888–2.888 | n/a |
| frame split Pacing | 0.000 | 0.000–0.000 | n/a |
| frame split Remainder | 0.833 | 0.833–0.833 | n/a |
| GPU frame commandBufferSpans | 2.888 | 2.888–2.888 | n/a |
| GPU frame envelope | 2.888 | 2.888–2.888 | n/a |
| input_to_present mean | 15.615 | 15.615–15.615 | n/a |
| input_to_present p99 | 21.987 | 21.987–21.987 | n/a |
| cursor_to_present mean | 6.656 | 6.656–6.656 | n/a |
| cursor_to_present p99 | 11.889 | 11.889–11.889 | n/a |
| frame_start_to_submit mean | 8.513 | 8.513–8.513 | n/a |
| frame_start_to_submit p99 | 11.155 | 11.155–11.155 | n/a |
| submit_to_present mean | 3.143 | 3.143–3.143 | n/a |
| submit_to_present p99 | 8.210 | 8.210–8.210 | n/a |

| Steady frames pooled over runs | Frames | Mean ms | p95 ms | p99 ms | Max ms |
|---|---:|---:|---:|---:|---:|
| first 75 of each run excluded | 225 | 11.773 | 14.773 | 19.102 | 19.977 |

| Fixed updates per rendered frame | Mean | Run min–max | Max in a frame |
|---|---:|---:|---:|
| update ticks | 0.80 | 0.80–0.80 | 6 |

| Run | Frame GPU supported | Valid / attempted | Invalid | Command buffers | Yaw deg (travel) | Overflow max entries / dropped (frames sampled) |
|---|---|---:|---:|---:|---:|---:|
| 1 | True | 300 / 300 | 0 | 300 | 0.000 (0.000) | 0 / 0 (0) |

| Run | Input latency end event | Samples / steady frames | Max frames in flight | Clock mapping error ms |
|---|---|---:|---:|---:|
| run-1 | gpu-complete | 225 / 225 | 0 | 0.0003 |

| Render device counter | Steady per frame, mean over runs | Run min–max | Max in a frame | Run total, mean |
|---|---:|---:|---:|---:|
| bufferPartialWriteAllocations | 0.000 | 0.000–0.000 | 1 | 1.0 |
| bufferPartialWriteAllocatedBytes | 0.000 | 0.000–0.000 | 4194304 | 4194304.0 |
| bufferStagedPatches | 4.000 | 4.000–4.000 | 4 | 1200.0 |
| bufferStagedBytes | 148.000 | 148.000–148.000 | 148 | 44400.0 |
| bufferFullReplacements | 15.000 | 15.000–15.000 | 18 | 4503.0 |
| bufferMidFrameWaits | 0.000 | 0.000–0.000 | 0 | 0.0 |
| renderPasses | 3.000 | 3.000–3.000 | 3 | 900.0 |
| draws | 4.000 | 4.000–4.000 | 4 | 1200.0 |
| commandBufferErrors | 0.000 | 0.000–0.000 | 0 | 0.0 |
| skippedFrames | 0.000 | 0.000–0.000 | 0 | 0.0 |

| GPU process allocation peak | Mean MiB | Run min–max MiB |
|---|---:|---:|
| sampled at each frame end | 213.9 | 213.9–213.9 |
