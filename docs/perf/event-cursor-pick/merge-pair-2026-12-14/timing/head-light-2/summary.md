| Measurement | Mean ms | Run min–max ms | One-sided 95% upper bound ms |
|---|---:|---:|---:|
| frame avg | 8.380 | 8.380–8.380 | n/a |
| frame p95 | 8.860 | 8.860–8.860 | n/a |
| frame p99 | 9.240 | 9.240–9.240 | n/a |
| steady frame avg | 8.330 | 8.330–8.330 | n/a |
| steady frame p95 | 8.840 | 8.840–8.840 | n/a |
| steady frame p99 | 9.170 | 9.170–9.170 | n/a |
| frame split INPUT | 0.012 | 0.012–0.012 | n/a |
| frame split UPDATE | 0.224 | 0.224–0.224 | n/a |
| frame split RENDER | 1.058 | 1.058–1.058 | n/a |
| frame split GPU | 4.973 | 4.973–4.973 | n/a |
| frame split Pacing | 6.805 | 6.805–6.805 | n/a |
| frame split Remainder | -4.691 | -4.691–-4.691 | n/a |
| GPU frame commandBufferSpans | 4.973 | 4.973–4.973 | n/a |
| GPU frame envelope | 4.973 | 4.973–4.973 | n/a |
| input_to_present mean | 10.712 | 10.712–10.712 | n/a |
| input_to_present p99 | 16.729 | 16.729–16.729 | n/a |
| cursor_to_present mean | 6.391 | 6.391–6.391 | n/a |
| cursor_to_present p99 | 8.200 | 8.200–8.200 | n/a |
| frame_start_to_submit mean | 1.289 | 1.289–1.289 | n/a |
| frame_start_to_submit p99 | 3.757 | 3.757–3.757 | n/a |
| submit_to_present mean | 5.385 | 5.385–5.385 | n/a |
| submit_to_present p99 | 6.668 | 6.668–6.668 | n/a |

| Steady frames pooled over runs | Frames | Mean ms | p95 ms | p99 ms | Max ms |
|---|---:|---:|---:|---:|---:|
| first 75 of each run excluded | 225 | 8.331 | 8.839 | 9.173 | 9.239 |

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
| bufferStagedPatches | 10.302 | 10.302–10.302 | 15 | 3084.0 |
| bufferStagedBytes | 250732.409 | 250732.409–250732.409 | 2316416 | 73225860.0 |
| bufferFullReplacements | 14.240 | 14.240–14.240 | 21 | 4265.0 |
| bufferMidFrameWaits | 0.000 | 0.000–0.000 | 0 | 0.0 |
| renderPasses | 3.000 | 3.000–3.000 | 3 | 900.0 |
| draws | 4.000 | 4.000–4.000 | 4 | 1200.0 |
| commandBufferErrors | 0.000 | 0.000–0.000 | 0 | 0.0 |
| skippedFrames | 0.000 | 0.000–0.000 | 0 | 0.0 |

| GPU process allocation peak | Mean MiB | Run min–max MiB |
|---|---:|---:|
| sampled at each frame end | 187.0 | 187.0–187.0 |
