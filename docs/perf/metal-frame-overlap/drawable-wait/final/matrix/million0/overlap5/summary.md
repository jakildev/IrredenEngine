| Measurement | Mean ms | Run min–max ms | One-sided 95% upper bound ms |
|---|---:|---:|---:|
| frame avg | 11.460 | 11.460–11.460 | n/a |
| frame p95 | 11.720 | 11.720–11.720 | n/a |
| frame p99 | 11.780 | 11.780–11.780 | n/a |
| steady frame avg | 11.470 | 11.470–11.470 | n/a |
| steady frame p95 | 11.720 | 11.720–11.720 | n/a |
| steady frame p99 | 11.770 | 11.770–11.770 | n/a |
| frame split INPUT | 0.001 | 0.001–0.001 | n/a |
| frame split UPDATE | 0.014 | 0.014–0.014 | n/a |
| frame split RENDER | 0.457 | 0.457–0.457 | n/a |
| frame split GPU | 10.946 | 10.946–10.946 | n/a |
| frame split Pacing | 0.000 | 0.000–0.000 | n/a |
| frame split Remainder | 0.043 | 0.043–0.043 | n/a |
| GPU frame commandBufferSpans | 10.946 | 10.946–10.946 | n/a |
| GPU frame envelope | 10.946 | 10.946–10.946 | n/a |
| input_to_present mean | 15.011 | 15.011–15.011 | n/a |
| input_to_present p99 | 23.317 | 23.317–23.317 | n/a |
| cursor_to_present mean | 11.480 | 11.480–11.480 | n/a |
| cursor_to_present p99 | 11.746 | 11.746–11.746 | n/a |
| frame_start_to_submit mean | 0.553 | 0.553–0.553 | n/a |
| frame_start_to_submit p99 | 0.867 | 0.867–0.867 | n/a |
| submit_to_present mean | 11.020 | 11.020–11.020 | n/a |
| submit_to_present p99 | 11.151 | 11.151–11.151 | n/a |

| Steady frames pooled over runs | Frames | Mean ms | p95 ms | p99 ms | Max ms |
|---|---:|---:|---:|---:|---:|
| first 75 of each run excluded | 225 | 11.467 | 11.724 | 11.765 | 11.874 |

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
| bufferStagedPatches | 5.382 | 5.382–5.382 | 8 | 1640.0 |
| bufferStagedBytes | 370658.951 | 370658.951–370658.951 | 2128572 | 126743616.0 |
| bufferFullReplacements | 13.213 | 13.213–13.213 | 19 | 4011.0 |
| bufferMidFrameWaits | 0.000 | 0.000–0.000 | 0 | 0.0 |
| renderPasses | 3.000 | 3.000–3.000 | 3 | 900.0 |
| draws | 4.000 | 4.000–4.000 | 4 | 1200.0 |
| commandBufferErrors | 0.000 | 0.000–0.000 | 0 | 0.0 |
| skippedFrames | 0.000 | 0.000–0.000 | 0 | 0.0 |

| GPU process allocation peak | Mean MiB | Run min–max MiB |
|---|---:|---:|
| sampled at each frame end | 333.8 | 333.8–333.8 |
