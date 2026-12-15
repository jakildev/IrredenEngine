| Measurement | Mean ms | Run min–max ms | One-sided 95% upper bound ms |
|---|---:|---:|---:|
| frame avg | 11.770 | 11.770–11.770 | n/a |
| frame p95 | 12.010 | 12.010–12.010 | n/a |
| frame p99 | 12.060 | 12.060–12.060 | n/a |
| steady frame avg | 11.760 | 11.760–11.760 | n/a |
| steady frame p95 | 12.010 | 12.010–12.010 | n/a |
| steady frame p99 | 12.060 | 12.060–12.060 | n/a |
| frame split INPUT | 0.001 | 0.001–0.001 | n/a |
| frame split UPDATE | 0.013 | 0.013–0.013 | n/a |
| frame split RENDER | 0.349 | 0.349–0.349 | n/a |
| frame split GPU | 11.170 | 11.170–11.170 | n/a |
| frame split Pacing | 0.000 | 0.000–0.000 | n/a |
| frame split Remainder | 0.233 | 0.233–0.233 | n/a |
| GPU frame commandBufferSpans | 11.170 | 11.170–11.170 | n/a |
| GPU frame envelope | 11.170 | 11.170–11.170 | n/a |
| input_to_present mean | 15.069 | 15.069–15.069 | n/a |
| input_to_present p99 | 23.612 | 23.612–23.612 | n/a |
| cursor_to_present mean | 11.596 | 11.596–11.596 | n/a |
| cursor_to_present p99 | 11.873 | 11.873–11.873 | n/a |
| frame_start_to_submit mean | 0.400 | 0.400–0.400 | n/a |
| frame_start_to_submit p99 | 0.502 | 0.502–0.502 | n/a |
| submit_to_present mean | 11.228 | 11.228–11.228 | n/a |
| submit_to_present p99 | 11.513 | 11.513–11.513 | n/a |
| presented_drawable_wait mean | 0.009 | 0.009–0.009 | n/a |
| presented_drawable_wait p99 | 0.019 | 0.019–0.019 | n/a |
| frame_cpu_work mean | 0.391 | 0.391–0.391 | n/a |
| frame_cpu_work p99 | 0.486 | 0.486–0.486 | n/a |

| Steady frames pooled over runs | Frames | Mean ms | p95 ms | p99 ms | Max ms |
|---|---:|---:|---:|---:|---:|
| first 75 of each run excluded | 225 | 11.758 | 12.008 | 12.056 | 12.145 |

| Fixed updates per rendered frame | Mean | Run min–max | Max in a frame |
|---|---:|---:|---:|
| update ticks | 0.70 | 0.70–0.70 | 1 |

| Run | Frame GPU supported | Valid / attempted | Invalid | Command buffers | Yaw deg (travel) | Overflow max entries / dropped (frames sampled) |
|---|---|---:|---:|---:|---:|---:|
| 1 | True | 300 / 300 | 0 | 300 | 0.000 (0.000) | 0 / 0 (0) |

| Run | Input latency end event | Samples / steady frames | Max frames in flight | Clock mapping error ms |
|---|---|---:|---:|---:|
| run-1 | gpu-complete | 224 / 225 | 0 | 0.0004 |

| Render device counter | Steady per frame, mean over runs | Run min–max | Max in a frame | Run total, mean |
|---|---:|---:|---:|---:|
| bufferPartialWriteAllocations | 0.000 | 0.000–0.000 | 0 | 0.0 |
| bufferPartialWriteAllocatedBytes | 0.000 | 0.000–0.000 | 0 | 0.0 |
| bufferStagedPatches | 5.000 | 5.000–5.000 | 5 | 1500.0 |
| bufferStagedBytes | 15776.000 | 15776.000–15776.000 | 15776 | 4732800.0 |
| bufferFullReplacements | 13.000 | 13.000–13.000 | 13 | 3900.0 |
| bufferMidFrameWaits | 0.000 | 0.000–0.000 | 0 | 0.0 |
| renderPasses | 3.000 | 3.000–3.000 | 3 | 900.0 |
| draws | 4.000 | 4.000–4.000 | 4 | 1200.0 |
| commandBufferErrors | 0.000 | 0.000–0.000 | 0 | 0.0 |
| skippedFrames | 0.000 | 0.000–0.000 | 0 | 0.0 |

| GPU process allocation peak | Mean MiB | Run min–max MiB |
|---|---:|---:|
| sampled at each frame end | 347.6 | 347.6–347.6 |
