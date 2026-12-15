| Measurement | Mean ms | Run min–max ms | One-sided 95% upper bound ms |
|---|---:|---:|---:|
| frame avg | 8.370 | 8.370–8.370 | n/a |
| frame p95 | 8.900 | 8.900–8.900 | n/a |
| frame p99 | 9.150 | 9.150–9.150 | n/a |
| steady frame avg | 8.330 | 8.330–8.330 | n/a |
| steady frame p95 | 8.900 | 8.900–8.900 | n/a |
| steady frame p99 | 9.000 | 9.000–9.000 | n/a |
| frame split INPUT | 0.013 | 0.013–0.013 | n/a |
| frame split UPDATE | 0.243 | 0.243–0.243 | n/a |
| frame split RENDER | 1.120 | 1.120–1.120 | n/a |
| frame split GPU | 4.974 | 4.974–4.974 | n/a |
| frame split Pacing | 6.771 | 6.771–6.771 | n/a |
| frame split Remainder | -4.751 | -4.751–-4.751 | n/a |
| GPU frame commandBufferSpans | 4.974 | 4.974–4.974 | n/a |
| GPU frame envelope | 4.974 | 4.974–4.974 | n/a |
| input_to_present mean | 10.778 | 10.778–10.778 | n/a |
| input_to_present p99 | 17.052 | 17.052–17.052 | n/a |
| cursor_to_present mean | 6.443 | 6.443–6.443 | n/a |
| cursor_to_present p99 | 8.321 | 8.321–8.321 | n/a |
| frame_start_to_submit mean | 1.362 | 1.362–1.362 | n/a |
| frame_start_to_submit p99 | 3.612 | 3.612–3.612 | n/a |
| submit_to_present mean | 5.386 | 5.386–5.386 | n/a |
| submit_to_present p99 | 6.681 | 6.681–6.681 | n/a |

| Steady frames pooled over runs | Frames | Mean ms | p95 ms | p99 ms | Max ms |
|---|---:|---:|---:|---:|---:|
| first 75 of each run excluded | 225 | 8.329 | 8.901 | 8.997 | 9.019 |

| Fixed updates per rendered frame | Mean | Run min–max | Max in a frame |
|---|---:|---:|---:|
| update ticks | 0.50 | 0.50–0.50 | 1 |

| Run | Frame GPU supported | Valid / attempted | Invalid | Command buffers | Yaw deg (travel) | Overflow max entries / dropped (frames sampled) |
|---|---|---:|---:|---:|---:|---:|
| 1 | True | 300 / 300 | 0 | 300 | 0.000 (0.000) | 0 / 0 (0) |

| Run | Input latency end event | Samples / steady frames | Max frames in flight | Clock mapping error ms |
|---|---|---:|---:|---:|
| run-1 | gpu-complete | 225 / 225 | 1 | 0.0003 |

| Render device counter | Steady per frame, mean over runs | Run min–max | Max in a frame | Run total, mean |
|---|---:|---:|---:|---:|
| bufferPartialWriteAllocations | 0.000 | 0.000–0.000 | 1 | 2.0 |
| bufferPartialWriteAllocatedBytes | 0.000 | 0.000–0.000 | 4194304 | 8388608.0 |
| bufferStagedPatches | 10.222 | 10.222–10.222 | 15 | 3085.0 |
| bufferStagedBytes | 278173.547 | 278173.547–278173.547 | 2114108 | 87853704.0 |
| bufferFullReplacements | 14.156 | 14.156–14.156 | 21 | 4258.0 |
| bufferMidFrameWaits | 0.000 | 0.000–0.000 | 0 | 0.0 |
| renderPasses | 3.000 | 3.000–3.000 | 3 | 900.0 |
| draws | 4.000 | 4.000–4.000 | 4 | 1200.0 |
| commandBufferErrors | 0.000 | 0.000–0.000 | 0 | 0.0 |
| skippedFrames | 0.000 | 0.000–0.000 | 0 | 0.0 |

| GPU process allocation peak | Mean MiB | Run min–max MiB |
|---|---:|---:|
| sampled at each frame end | 187.0 | 187.0–187.0 |
