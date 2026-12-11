| Measurement | Mean ms | Run min–max ms | One-sided 95% upper bound ms |
|---|---:|---:|---:|
| frame avg | 16.880 | 16.880–16.880 | n/a |
| frame p95 | 16.910 | 16.910–16.910 | n/a |
| frame p99 | 22.320 | 22.320–22.320 | n/a |
| steady frame avg | 16.630 | 16.630–16.630 | n/a |
| steady frame p95 | 16.910 | 16.910–16.910 | n/a |
| steady frame p99 | 17.010 | 17.010–17.010 | n/a |
| frame split INPUT | 0.002 | 0.002–0.002 | n/a |
| frame split UPDATE | 5.574 | 5.574–5.574 | n/a |
| frame split RENDER | 5.287 | 5.287–5.287 | n/a |
| frame split GPU | 11.249 | 11.249–11.249 | n/a |
| frame split Pacing | 0.000 | 0.000–0.000 | n/a |
| frame split Remainder | -5.231 | -5.231–-5.231 | n/a |
| GPU frame commandBufferSpans | 11.249 | 11.249–11.249 | n/a |
| GPU frame envelope | 11.249 | 11.249–11.249 | n/a |
| input_to_present mean | 22.580 | 22.580–22.580 | n/a |
| input_to_present p99 | 23.419 | 23.419–23.419 | n/a |
| cursor_to_present mean | 16.942 | 16.942–16.942 | n/a |
| cursor_to_present p99 | 17.883 | 17.883–17.883 | n/a |
| frame_start_to_submit mean | 10.877 | 10.877–10.877 | n/a |
| frame_start_to_submit p99 | 11.296 | 11.296–11.296 | n/a |
| submit_to_present mean | 11.738 | 11.738–11.738 | n/a |
| submit_to_present p99 | 12.437 | 12.437–12.437 | n/a |

| Steady frames pooled over runs | Frames | Mean ms | p95 ms | p99 ms | Max ms |
|---|---:|---:|---:|---:|---:|
| first 75 of each run excluded | 225 | 16.630 | 16.912 | 17.014 | 17.170 |

| Fixed updates per rendered frame | Mean | Run min–max | Max in a frame |
|---|---:|---:|---:|
| update ticks | 1.00 | 1.00–1.00 | 8 |

| Run | Frame GPU supported | Valid / attempted | Invalid | Command buffers | Yaw deg (travel) | Overflow max entries / dropped (frames sampled) |
|---|---|---:|---:|---:|---:|---:|
| 1 | True | 300 / 300 | 0 | 300 | 0.000 (0.000) | 0 / 0 (0) |

| Run | Input latency end event | Samples / steady frames | Max frames in flight | Clock mapping error ms |
|---|---|---:|---:|---:|
| run-1 | gpu-complete | 225 / 225 | 1 | 0.0003 |

| Render device counter | Steady per frame, mean over runs | Run min–max | Max in a frame | Run total, mean |
|---|---:|---:|---:|---:|
| bufferPartialWriteAllocations | 0.000 | 0.000–0.000 | 3 | 5.0 |
| bufferPartialWriteAllocatedBytes | 0.000 | 0.000–0.000 | 41943040 | 62914560.0 |
| bufferStagedPatches | 6.000 | 6.000–6.000 | 9 | 1935.0 |
| bufferStagedBytes | 15997681.351 | 15997681.351–15997681.351 | 36140776 | 4913749528.0 |
| bufferFullReplacements | 13.000 | 13.000–13.000 | 19 | 4161.0 |
| bufferMidFrameWaits | 0.000 | 0.000–0.000 | 0 | 0.0 |
| renderPasses | 3.000 | 3.000–3.000 | 3 | 900.0 |
| draws | 4.000 | 4.000–4.000 | 4 | 1200.0 |
| commandBufferErrors | 0.000 | 0.000–0.000 | 0 | 0.0 |
| skippedFrames | 0.000 | 0.000–0.000 | 0 | 0.0 |

| GPU process allocation peak | Mean MiB | Run min–max MiB |
|---|---:|---:|
| sampled at each frame end | 363.7 | 363.7–363.7 |
