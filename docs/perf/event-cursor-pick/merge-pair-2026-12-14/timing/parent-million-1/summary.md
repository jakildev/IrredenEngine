| Measurement | Mean ms | Run min–max ms | One-sided 95% upper bound ms |
|---|---:|---:|---:|
| frame avg | 11.990 | 11.990–11.990 | n/a |
| frame p95 | 12.900 | 12.900–12.900 | n/a |
| frame p99 | 13.210 | 13.210–13.210 | n/a |
| steady frame avg | 11.810 | 11.810–11.810 | n/a |
| steady frame p95 | 12.730 | 12.730–12.730 | n/a |
| steady frame p99 | 13.020 | 13.020–13.020 | n/a |
| frame split INPUT | 0.004 | 0.004–0.004 | n/a |
| frame split UPDATE | 0.042 | 0.042–0.042 | n/a |
| frame split RENDER | 1.551 | 1.551–1.551 | n/a |
| frame split GPU | 11.076 | 11.076–11.076 | n/a |
| frame split Pacing | 0.000 | 0.000–0.000 | n/a |
| frame split Remainder | -0.687 | -0.687–-0.687 | n/a |
| GPU frame commandBufferSpans | 11.076 | 11.076–11.076 | n/a |
| GPU frame envelope | 11.076 | 11.076–11.076 | n/a |
| input_to_present mean | 15.967 | 15.967–15.967 | n/a |
| input_to_present p99 | 26.727 | 26.727–26.727 | n/a |
| cursor_to_present mean | 12.504 | 12.504–12.504 | n/a |
| cursor_to_present p99 | 14.665 | 14.665–14.665 | n/a |
| frame_start_to_submit mean | 1.419 | 1.419–1.419 | n/a |
| frame_start_to_submit p99 | 3.163 | 3.163–3.163 | n/a |
| submit_to_present mean | 11.174 | 11.174–11.174 | n/a |
| submit_to_present p99 | 12.073 | 12.073–12.073 | n/a |

| Steady frames pooled over runs | Frames | Mean ms | p95 ms | p99 ms | Max ms |
|---|---:|---:|---:|---:|---:|
| first 75 of each run excluded | 225 | 11.808 | 12.726 | 13.019 | 13.214 |

| Fixed updates per rendered frame | Mean | Run min–max | Max in a frame |
|---|---:|---:|---:|
| update ticks | 0.70 | 0.70–0.70 | 1 |

| Run | Frame GPU supported | Valid / attempted | Invalid | Command buffers | Yaw deg (travel) | Overflow max entries / dropped (frames sampled) |
|---|---|---:|---:|---:|---:|---:|
| 1 | True | 300 / 300 | 0 | 300 | 0.000 (0.000) | 0 / 0 (0) |

| Run | Input latency end event | Samples / steady frames | Max frames in flight | Clock mapping error ms |
|---|---|---:|---:|---:|
| run-1 | gpu-complete | 224 / 225 | 1 | 0.0003 |

| Render device counter | Steady per frame, mean over runs | Run min–max | Max in a frame | Run total, mean |
|---|---:|---:|---:|---:|
| bufferPartialWriteAllocations | 0.000 | 0.000–0.000 | 0 | 0.0 |
| bufferPartialWriteAllocatedBytes | 0.000 | 0.000–0.000 | 0 | 0.0 |
| bufferStagedPatches | 7.293 | 7.293–7.293 | 8 | 2187.0 |
| bufferStagedBytes | 1842073.280 | 1842073.280–1842073.280 | 2128572 | 556738180.0 |
| bufferFullReplacements | 15.933 | 15.933–15.933 | 19 | 4735.0 |
| bufferMidFrameWaits | 0.000 | 0.000–0.000 | 0 | 0.0 |
| renderPasses | 3.000 | 3.000–3.000 | 3 | 900.0 |
| draws | 4.000 | 4.000–4.000 | 4 | 1200.0 |
| commandBufferErrors | 0.000 | 0.000–0.000 | 0 | 0.0 |
| skippedFrames | 0.000 | 0.000–0.000 | 0 | 0.0 |

| GPU process allocation peak | Mean MiB | Run min–max MiB |
|---|---:|---:|
| sampled at each frame end | 334.1 | 334.1–334.1 |
