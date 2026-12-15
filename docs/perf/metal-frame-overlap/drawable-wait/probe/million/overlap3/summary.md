| Measurement | Mean ms | Run min–max ms | One-sided 95% upper bound ms |
|---|---:|---:|---:|
| frame avg | 11.590 | 11.590–11.590 | n/a |
| frame p95 | 12.150 | 12.150–12.150 | n/a |
| frame p99 | 12.420 | 12.420–12.420 | n/a |
| steady frame avg | 11.580 | 11.580–11.580 | n/a |
| steady frame p95 | 11.930 | 11.930–11.930 | n/a |
| steady frame p99 | 12.330 | 12.330–12.330 | n/a |
| frame split INPUT | 0.002 | 0.002–0.002 | n/a |
| frame split UPDATE | 0.022 | 0.022–0.022 | n/a |
| frame split RENDER | 0.662 | 0.662–0.662 | n/a |
| frame split GPU | 11.154 | 11.154–11.154 | n/a |
| frame split Pacing | 0.000 | 0.000–0.000 | n/a |
| frame split Remainder | -0.250 | -0.250–-0.250 | n/a |
| GPU frame commandBufferSpans | 11.154 | 11.154–11.154 | n/a |
| GPU frame envelope | 11.154 | 11.154–11.154 | n/a |
| input_to_present mean | 15.467 | 15.467–15.467 | n/a |
| input_to_present p99 | 24.317 | 24.317–24.317 | n/a |
| cursor_to_present mean | 11.921 | 11.921–11.921 | n/a |
| cursor_to_present p99 | 12.567 | 12.567–12.567 | n/a |
| frame_start_to_submit mean | 0.740 | 0.740–0.740 | n/a |
| frame_start_to_submit p99 | 1.537 | 1.537–1.537 | n/a |
| submit_to_present mean | 11.241 | 11.241–11.241 | n/a |
| submit_to_present p99 | 11.513 | 11.513–11.513 | n/a |
| presented_drawable_wait mean | 0.018 | 0.018–0.018 | n/a |
| presented_drawable_wait p99 | 0.043 | 0.043–0.043 | n/a |
| frame_cpu_work mean | 0.723 | 0.723–0.723 | n/a |
| frame_cpu_work p99 | 1.496 | 1.496–1.496 | n/a |

| Steady frames pooled over runs | Frames | Mean ms | p95 ms | p99 ms | Max ms |
|---|---:|---:|---:|---:|---:|
| first 75 of each run excluded | 225 | 11.581 | 11.928 | 12.328 | 12.414 |

| Fixed updates per rendered frame | Mean | Run min–max | Max in a frame |
|---|---:|---:|---:|
| update ticks | 0.70 | 0.70–0.70 | 1 |

| Run | Frame GPU supported | Valid / attempted | Invalid | Command buffers | Yaw deg (travel) | Overflow max entries / dropped (frames sampled) |
|---|---|---:|---:|---:|---:|---:|
| 1 | True | 300 / 300 | 0 | 300 | 0.000 (0.000) | 0 / 0 (0) |

| Run | Input latency end event | Samples / steady frames | Max frames in flight | Clock mapping error ms |
|---|---|---:|---:|---:|
| run-1 | gpu-complete | 224 / 225 | 1 | 0.0002 |

| Render device counter | Steady per frame, mean over runs | Run min–max | Max in a frame | Run total, mean |
|---|---:|---:|---:|---:|
| bufferPartialWriteAllocations | 0.000 | 0.000–0.000 | 0 | 0.0 |
| bufferPartialWriteAllocatedBytes | 0.000 | 0.000–0.000 | 0 | 0.0 |
| bufferStagedPatches | 7.271 | 7.271–7.271 | 8 | 2179.0 |
| bufferStagedBytes | 1786635.004 | 1786635.004–1786635.004 | 2128572 | 529756300.0 |
| bufferFullReplacements | 15.880 | 15.880–15.880 | 19 | 4785.0 |
| bufferMidFrameWaits | 0.000 | 0.000–0.000 | 0 | 0.0 |
| renderPasses | 3.000 | 3.000–3.000 | 3 | 900.0 |
| draws | 4.000 | 4.000–4.000 | 4 | 1200.0 |
| commandBufferErrors | 0.000 | 0.000–0.000 | 0 | 0.0 |
| skippedFrames | 0.000 | 0.000–0.000 | 0 | 0.0 |

| GPU process allocation peak | Mean MiB | Run min–max MiB |
|---|---:|---:|
| sampled at each frame end | 361.7 | 361.7–361.7 |
