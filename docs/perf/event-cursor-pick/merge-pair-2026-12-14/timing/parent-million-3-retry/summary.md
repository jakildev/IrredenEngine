| Measurement | Mean ms | Run min–max ms | One-sided 95% upper bound ms |
|---|---:|---:|---:|
| frame avg | 11.540 | 11.540–11.540 | n/a |
| frame p95 | 11.810 | 11.810–11.810 | n/a |
| frame p99 | 11.990 | 11.990–11.990 | n/a |
| steady frame avg | 11.560 | 11.560–11.560 | n/a |
| steady frame p95 | 11.830 | 11.830–11.830 | n/a |
| steady frame p99 | 11.990 | 11.990–11.990 | n/a |
| frame split INPUT | 0.001 | 0.001–0.001 | n/a |
| frame split UPDATE | 0.013 | 0.013–0.013 | n/a |
| frame split RENDER | 0.412 | 0.412–0.412 | n/a |
| frame split GPU | 11.065 | 11.065–11.065 | n/a |
| frame split Pacing | 0.000 | 0.000–0.000 | n/a |
| frame split Remainder | 0.046 | 0.046–0.046 | n/a |
| GPU frame commandBufferSpans | 11.065 | 11.065–11.065 | n/a |
| GPU frame envelope | 11.065 | 11.065–11.065 | n/a |
| input_to_present mean | 15.147 | 15.147–15.147 | n/a |
| input_to_present p99 | 23.657 | 23.657–23.657 | n/a |
| cursor_to_present mean | 11.580 | 11.580–11.580 | n/a |
| cursor_to_present p99 | 12.116 | 12.116–12.116 | n/a |
| frame_start_to_submit mean | 0.529 | 0.529–0.529 | n/a |
| frame_start_to_submit p99 | 0.965 | 0.965–0.965 | n/a |
| submit_to_present mean | 11.140 | 11.140–11.140 | n/a |
| submit_to_present p99 | 11.490 | 11.490–11.490 | n/a |

| Steady frames pooled over runs | Frames | Mean ms | p95 ms | p99 ms | Max ms |
|---|---:|---:|---:|---:|---:|
| first 75 of each run excluded | 225 | 11.560 | 11.826 | 11.995 | 12.202 |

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
| bufferStagedPatches | 5.902 | 5.902–5.902 | 8 | 1773.0 |
| bufferStagedBytes | 709331.431 | 709331.431–709331.431 | 2128572 | 211458620.0 |
| bufferFullReplacements | 14.213 | 14.213–14.213 | 19 | 4281.0 |
| bufferMidFrameWaits | 0.000 | 0.000–0.000 | 0 | 0.0 |
| renderPasses | 3.000 | 3.000–3.000 | 3 | 900.0 |
| draws | 4.000 | 4.000–4.000 | 4 | 1200.0 |
| commandBufferErrors | 0.000 | 0.000–0.000 | 0 | 0.0 |
| skippedFrames | 0.000 | 0.000–0.000 | 0 | 0.0 |

| GPU process allocation peak | Mean MiB | Run min–max MiB |
|---|---:|---:|
| sampled at each frame end | 334.1 | 334.1–334.1 |
