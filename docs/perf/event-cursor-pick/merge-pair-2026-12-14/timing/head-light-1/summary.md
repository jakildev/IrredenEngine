| Measurement | Mean ms | Run min–max ms | One-sided 95% upper bound ms |
|---|---:|---:|---:|
| frame avg | 8.380 | 8.380–8.380 | n/a |
| frame p95 | 8.810 | 8.810–8.810 | n/a |
| frame p99 | 10.340 | 10.340–10.340 | n/a |
| steady frame avg | 8.330 | 8.330–8.330 | n/a |
| steady frame p95 | 8.810 | 8.810–8.810 | n/a |
| steady frame p99 | 9.100 | 9.100–9.100 | n/a |
| frame split INPUT | 0.018 | 0.018–0.018 | n/a |
| frame split UPDATE | 0.435 | 0.435–0.435 | n/a |
| frame split RENDER | 1.675 | 1.675–1.675 | n/a |
| frame split GPU | 3.245 | 3.245–3.245 | n/a |
| frame split Pacing | 5.934 | 5.934–5.934 | n/a |
| frame split Remainder | -2.927 | -2.927–-2.927 | n/a |
| GPU frame commandBufferSpans | 3.245 | 3.245–3.245 | n/a |
| GPU frame envelope | 3.245 | 3.245–3.245 | n/a |
| input_to_present mean | 9.728 | 9.728–9.728 | n/a |
| input_to_present p99 | 14.226 | 14.226–14.226 | n/a |
| cursor_to_present mean | 5.239 | 5.239–5.239 | n/a |
| cursor_to_present p99 | 8.184 | 8.184–8.184 | n/a |
| frame_start_to_submit mean | 2.356 | 2.356–2.356 | n/a |
| frame_start_to_submit p99 | 3.655 | 3.655–3.655 | n/a |
| submit_to_present mean | 3.463 | 3.463–3.463 | n/a |
| submit_to_present p99 | 6.180 | 6.180–6.180 | n/a |

| Steady frames pooled over runs | Frames | Mean ms | p95 ms | p99 ms | Max ms |
|---|---:|---:|---:|---:|---:|
| first 75 of each run excluded | 225 | 8.331 | 8.805 | 9.101 | 10.340 |

| Fixed updates per rendered frame | Mean | Run min–max | Max in a frame |
|---|---:|---:|---:|
| update ticks | 0.50 | 0.50–0.50 | 1 |

| Run | Frame GPU supported | Valid / attempted | Invalid | Command buffers | Yaw deg (travel) | Overflow max entries / dropped (frames sampled) |
|---|---|---:|---:|---:|---:|---:|
| 1 | True | 300 / 300 | 0 | 300 | 0.000 (0.000) | 0 / 0 (0) |

| Run | Input latency end event | Samples / steady frames | Max frames in flight | Clock mapping error ms |
|---|---|---:|---:|---:|
| run-1 | gpu-complete | 225 / 225 | 1 | 0.0002 |

| Render device counter | Steady per frame, mean over runs | Run min–max | Max in a frame | Run total, mean |
|---|---:|---:|---:|---:|
| bufferPartialWriteAllocations | 0.000 | 0.000–0.000 | 1 | 2.0 |
| bufferPartialWriteAllocatedBytes | 0.000 | 0.000–0.000 | 4194304 | 8388608.0 |
| bufferStagedPatches | 10.289 | 10.289–10.289 | 15 | 3088.0 |
| bufferStagedBytes | 241411.111 | 241411.111–241411.111 | 2114108 | 71161748.0 |
| bufferFullReplacements | 14.227 | 14.227–14.227 | 21 | 4272.0 |
| bufferMidFrameWaits | 0.000 | 0.000–0.000 | 0 | 0.0 |
| renderPasses | 3.000 | 3.000–3.000 | 3 | 900.0 |
| draws | 4.000 | 4.000–4.000 | 4 | 1200.0 |
| commandBufferErrors | 0.000 | 0.000–0.000 | 0 | 0.0 |
| skippedFrames | 0.000 | 0.000–0.000 | 0 | 0.0 |

| GPU process allocation peak | Mean MiB | Run min–max MiB |
|---|---:|---:|
| sampled at each frame end | 187.0 | 187.0–187.0 |
