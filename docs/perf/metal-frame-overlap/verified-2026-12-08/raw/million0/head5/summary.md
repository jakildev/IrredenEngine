| Measurement | Mean ms | Run min–max ms | One-sided 95% upper bound ms |
|---|---:|---:|---:|
| frame avg | 11.570 | 11.570–11.570 | n/a |
| frame p95 | 11.800 | 11.800–11.800 | n/a |
| frame p99 | 11.990 | 11.990–11.990 | n/a |
| steady frame avg | 11.600 | 11.600–11.600 | n/a |
| steady frame p95 | 11.810 | 11.810–11.810 | n/a |
| steady frame p99 | 11.970 | 11.970–11.970 | n/a |
| frame split INPUT | 0.001 | 0.001–0.001 | n/a |
| frame split UPDATE | 0.013 | 0.013–0.013 | n/a |
| frame split RENDER | 0.450 | 0.450–0.450 | n/a |
| frame split GPU | 11.054 | 11.054–11.054 | n/a |
| frame split Pacing | 0.000 | 0.000–0.000 | n/a |
| frame split Remainder | 0.053 | 0.053–0.053 | n/a |
| GPU frame commandBufferSpans | 11.054 | 11.054–11.054 | n/a |
| GPU frame envelope | 11.054 | 11.054–11.054 | n/a |
| input_to_present mean | 15.128 | 15.128–15.128 | n/a |
| input_to_present p99 | 23.581 | 23.581–23.581 | n/a |
| cursor_to_present mean | 11.605 | 11.605–11.605 | n/a |
| cursor_to_present p99 | 11.979 | 11.979–11.979 | n/a |
| frame_start_to_submit mean | 0.591 | 0.591–0.591 | n/a |
| frame_start_to_submit p99 | 0.955 | 0.955–0.955 | n/a |
| submit_to_present mean | 11.126 | 11.126–11.126 | n/a |
| submit_to_present p99 | 11.466 | 11.466–11.466 | n/a |

| Steady frames pooled over runs | Frames | Mean ms | p95 ms | p99 ms | Max ms |
|---|---:|---:|---:|---:|---:|
| first 75 of each run excluded | 225 | 11.598 | 11.806 | 11.975 | 12.513 |

| Fixed updates per rendered frame | Mean | Run min–max | Max in a frame |
|---|---:|---:|---:|
| update ticks | 0.70 | 0.70–0.70 | 1 |

| Run | Frame GPU supported | Valid / attempted | Invalid | Command buffers | Yaw deg (travel) | Overflow max entries / dropped (frames sampled) |
|---|---|---:|---:|---:|---:|---:|
| 1 | True | 300 / 300 | 0 | 300 | 0.000 (0.000) | 0 / 0 (0) |

| Run | Input latency end event | Samples / steady frames | Max frames in flight | Clock mapping error ms |
|---|---|---:|---:|---:|
| run-1 | gpu-complete | 224 / 225 | 1 | 0.0001 |

| Render device counter | Steady per frame, mean over runs | Run min–max | Max in a frame | Run total, mean |
|---|---:|---:|---:|---:|
| bufferPartialWriteAllocations | 0.000 | 0.000–0.000 | 0 | 0.0 |
| bufferPartialWriteAllocatedBytes | 0.000 | 0.000–0.000 | 0 | 0.0 |
| bufferStagedPatches | 5.818 | 5.818–5.818 | 8 | 1766.0 |
| bufferStagedBytes | 643738.916 | 643738.916–643738.916 | 2128572 | 205151488.0 |
| bufferFullReplacements | 14.067 | 14.067–14.067 | 19 | 4280.0 |
| bufferMidFrameWaits | 0.000 | 0.000–0.000 | 0 | 0.0 |
| renderPasses | 3.000 | 3.000–3.000 | 3 | 900.0 |
| draws | 4.000 | 4.000–4.000 | 4 | 1200.0 |
| commandBufferErrors | 0.000 | 0.000–0.000 | 0 | 0.0 |
| skippedFrames | 0.000 | 0.000–0.000 | 0 | 0.0 |

| GPU process allocation peak | Mean MiB | Run min–max MiB |
|---|---:|---:|
| sampled at each frame end | 334.1 | 334.1–334.1 |
