| Measurement | Mean ms | Run min–max ms | One-sided 95% upper bound ms |
|---|---:|---:|---:|
| frame avg | 9.770 | 9.770–9.770 | n/a |
| frame p95 | 10.140 | 10.140–10.140 | n/a |
| frame p99 | 10.860 | 10.860–10.860 | n/a |
| steady frame avg | 9.740 | 9.740–9.740 | n/a |
| steady frame p95 | 10.030 | 10.030–10.030 | n/a |
| steady frame p99 | 10.480 | 10.480–10.480 | n/a |
| frame split INPUT | 0.001 | 0.001–0.001 | n/a |
| frame split UPDATE | 0.015 | 0.015–0.015 | n/a |
| frame split RENDER | 1.237 | 1.237–1.237 | n/a |
| frame split GPU | 9.059 | 9.059–9.059 | n/a |
| frame split Pacing | 0.000 | 0.000–0.000 | n/a |
| frame split Remainder | -0.541 | -0.541–-0.541 | n/a |
| GPU frame commandBufferSpans | 9.059 | 9.059–9.059 | n/a |
| GPU frame envelope | 9.059 | 9.059–9.059 | n/a |
| input_to_present mean | 14.462 | 14.462–14.462 | n/a |
| input_to_present p99 | 20.866 | 20.866–20.866 | n/a |
| cursor_to_present mean | 10.400 | 10.400–10.400 | n/a |
| cursor_to_present p99 | 11.866 | 11.866–11.866 | n/a |
| frame_start_to_submit mean | 1.312 | 1.312–1.312 | n/a |
| frame_start_to_submit p99 | 2.068 | 2.068–2.068 | n/a |
| submit_to_present mean | 9.120 | 9.120–9.120 | n/a |
| submit_to_present p99 | 10.078 | 10.078–10.078 | n/a |

| Steady frames pooled over runs | Frames | Mean ms | p95 ms | p99 ms | Max ms |
|---|---:|---:|---:|---:|---:|
| first 75 of each run excluded | 225 | 9.742 | 10.033 | 10.482 | 10.878 |

| Fixed updates per rendered frame | Mean | Run min–max | Max in a frame |
|---|---:|---:|---:|
| update ticks | 0.60 | 0.60–0.60 | 1 |

| Run | Frame GPU supported | Valid / attempted | Invalid | Command buffers | Yaw deg (travel) | Overflow max entries / dropped (frames sampled) |
|---|---|---:|---:|---:|---:|---:|
| 1 | True | 300 / 300 | 0 | 300 | 58.310 (0.000) | 58515 / 0 (300) |

| Run | Input latency end event | Samples / steady frames | Max frames in flight | Clock mapping error ms |
|---|---|---:|---:|---:|
| run-1 | gpu-complete | 224 / 225 | 1 | 0.0003 |

| Render device counter | Steady per frame, mean over runs | Run min–max | Max in a frame | Run total, mean |
|---|---:|---:|---:|---:|
| bufferPartialWriteAllocations | 0.000 | 0.000–0.000 | 0 | 0.0 |
| bufferPartialWriteAllocatedBytes | 0.000 | 0.000–0.000 | 0 | 0.0 |
| bufferStagedPatches | 45.502 | 45.502–45.502 | 46 | 13639.0 |
| bufferStagedBytes | 1891790.951 | 1891790.951–1891790.951 | 2129116 | 559779948.0 |
| bufferFullReplacements | 32.160 | 32.160–32.160 | 35 | 9640.0 |
| bufferMidFrameWaits | 0.000 | 0.000–0.000 | 0 | 0.0 |
| renderPasses | 5.000 | 5.000–5.000 | 5 | 1500.0 |
| draws | 11.000 | 11.000–11.000 | 11 | 3300.0 |
| commandBufferErrors | 0.000 | 0.000–0.000 | 0 | 0.0 |
| skippedFrames | 0.000 | 0.000–0.000 | 0 | 0.0 |

| GPU process allocation peak | Mean MiB | Run min–max MiB |
|---|---:|---:|
| sampled at each frame end | 755.7 | 755.7–755.7 |
