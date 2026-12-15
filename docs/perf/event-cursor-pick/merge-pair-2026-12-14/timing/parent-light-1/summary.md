| Measurement | Mean ms | Run min–max ms | One-sided 95% upper bound ms |
|---|---:|---:|---:|
| frame avg | 8.370 | 8.370–8.370 | n/a |
| frame p95 | 8.890 | 8.890–8.890 | n/a |
| frame p99 | 9.160 | 9.160–9.160 | n/a |
| steady frame avg | 8.330 | 8.330–8.330 | n/a |
| steady frame p95 | 8.810 | 8.810–8.810 | n/a |
| steady frame p99 | 9.010 | 9.010–9.010 | n/a |
| frame split INPUT | 0.020 | 0.020–0.020 | n/a |
| frame split UPDATE | 0.315 | 0.315–0.315 | n/a |
| frame split RENDER | 1.675 | 1.675–1.675 | n/a |
| frame split GPU | 5.006 | 5.006–5.006 | n/a |
| frame split Pacing | 6.052 | 6.052–6.052 | n/a |
| frame split Remainder | -4.699 | -4.699–-4.699 | n/a |
| GPU frame commandBufferSpans | 5.006 | 5.006–5.006 | n/a |
| GPU frame envelope | 5.006 | 5.006–5.006 | n/a |
| input_to_present mean | 11.770 | 11.770–11.770 | n/a |
| input_to_present p99 | 17.028 | 17.028–17.028 | n/a |
| cursor_to_present mean | 7.351 | 7.351–7.351 | n/a |
| cursor_to_present p99 | 8.985 | 8.985–8.985 | n/a |
| frame_start_to_submit mean | 2.252 | 2.252–2.252 | n/a |
| frame_start_to_submit p99 | 4.216 | 4.216–4.216 | n/a |
| submit_to_present mean | 5.553 | 5.553–5.553 | n/a |
| submit_to_present p99 | 6.741 | 6.741–6.741 | n/a |

| Steady frames pooled over runs | Frames | Mean ms | p95 ms | p99 ms | Max ms |
|---|---:|---:|---:|---:|---:|
| first 75 of each run excluded | 225 | 8.329 | 8.812 | 9.008 | 9.164 |

| Fixed updates per rendered frame | Mean | Run min–max | Max in a frame |
|---|---:|---:|---:|
| update ticks | 0.50 | 0.50–0.50 | 2 |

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
| bufferStagedPatches | 10.693 | 10.693–10.693 | 15 | 3203.0 |
| bufferStagedBytes | 512235.982 | 512235.982–512235.982 | 2316416 | 157028492.0 |
| bufferFullReplacements | 14.489 | 14.489–14.489 | 21 | 4347.0 |
| bufferMidFrameWaits | 0.000 | 0.000–0.000 | 0 | 0.0 |
| renderPasses | 3.000 | 3.000–3.000 | 3 | 900.0 |
| draws | 4.000 | 4.000–4.000 | 4 | 1200.0 |
| commandBufferErrors | 0.000 | 0.000–0.000 | 0 | 0.0 |
| skippedFrames | 0.000 | 0.000–0.000 | 0 | 0.0 |

| GPU process allocation peak | Mean MiB | Run min–max MiB |
|---|---:|---:|
| sampled at each frame end | 187.0 | 187.0–187.0 |
