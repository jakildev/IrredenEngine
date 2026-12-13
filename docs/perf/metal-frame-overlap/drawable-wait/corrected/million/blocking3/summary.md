| Measurement | Mean ms | Run min–max ms | One-sided 95% upper bound ms |
|---|---:|---:|---:|
| frame avg | 11.760 | 11.760–11.760 | n/a |
| frame p95 | 11.980 | 11.980–11.980 | n/a |
| frame p99 | 12.120 | 12.120–12.120 | n/a |
| steady frame avg | 11.750 | 11.750–11.750 | n/a |
| steady frame p95 | 11.950 | 11.950–11.950 | n/a |
| steady frame p99 | 12.100 | 12.100–12.100 | n/a |
| frame split INPUT | 0.001 | 0.001–0.001 | n/a |
| frame split UPDATE | 0.014 | 0.014–0.014 | n/a |
| frame split RENDER | 0.360 | 0.360–0.360 | n/a |
| frame split GPU | 11.153 | 11.153–11.153 | n/a |
| frame split Pacing | 0.000 | 0.000–0.000 | n/a |
| frame split Remainder | 0.230 | 0.230–0.230 | n/a |
| GPU frame commandBufferSpans | 11.153 | 11.153–11.153 | n/a |
| GPU frame envelope | 11.153 | 11.153–11.153 | n/a |
| input_to_present mean | 15.064 | 15.064–15.064 | n/a |
| input_to_present p99 | 23.597 | 23.597–23.597 | n/a |
| cursor_to_present mean | 11.593 | 11.593–11.593 | n/a |
| cursor_to_present p99 | 11.896 | 11.896–11.896 | n/a |
| frame_start_to_submit mean | 0.410 | 0.410–0.410 | n/a |
| frame_start_to_submit p99 | 0.492 | 0.492–0.492 | n/a |
| submit_to_present mean | 11.216 | 11.216–11.216 | n/a |
| submit_to_present p99 | 11.511 | 11.511–11.511 | n/a |
| presented_drawable_wait mean | 0.009 | 0.009–0.009 | n/a |
| presented_drawable_wait p99 | 0.015 | 0.015–0.015 | n/a |
| frame_cpu_work mean | 0.401 | 0.401–0.401 | n/a |
| frame_cpu_work p99 | 0.482 | 0.482–0.482 | n/a |

| Steady frames pooled over runs | Frames | Mean ms | p95 ms | p99 ms | Max ms |
|---|---:|---:|---:|---:|---:|
| first 75 of each run excluded | 225 | 11.754 | 11.946 | 12.101 | 12.252 |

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
