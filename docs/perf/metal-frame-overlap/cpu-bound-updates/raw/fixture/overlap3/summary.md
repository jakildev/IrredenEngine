| Measurement | Mean ms | Run min–max ms | One-sided 95% upper bound ms |
|---|---:|---:|---:|
| frame avg | 16.960 | 16.960–16.960 | n/a |
| frame p95 | 16.970 | 16.970–16.970 | n/a |
| frame p99 | 23.430 | 23.430–23.430 | n/a |
| steady frame avg | 16.670 | 16.670–16.670 | n/a |
| steady frame p95 | 16.970 | 16.970–16.970 | n/a |
| steady frame p99 | 17.160 | 17.160–17.160 | n/a |
| frame split INPUT | 0.002 | 0.002–0.002 | n/a |
| frame split UPDATE | 5.786 | 5.786–5.786 | n/a |
| frame split RENDER | 5.263 | 5.263–5.263 | n/a |
| frame split GPU | 11.249 | 11.249–11.249 | n/a |
| frame split Pacing | 0.000 | 0.000–0.000 | n/a |
| frame split Remainder | -5.340 | -5.340–-5.340 | n/a |
| GPU frame commandBufferSpans | 11.249 | 11.249–11.249 | n/a |
| GPU frame envelope | 11.249 | 11.249–11.249 | n/a |
| input_to_present mean | 22.733 | 22.733–22.733 | n/a |
| input_to_present p99 | 23.719 | 23.719–23.719 | n/a |
| cursor_to_present mean | 16.864 | 16.864–16.864 | n/a |
| cursor_to_present p99 | 17.944 | 17.944–17.944 | n/a |
| frame_start_to_submit mean | 11.084 | 11.084–11.084 | n/a |
| frame_start_to_submit p99 | 11.580 | 11.580–11.580 | n/a |
| submit_to_present mean | 11.681 | 11.681–11.681 | n/a |
| submit_to_present p99 | 12.723 | 12.723–12.723 | n/a |

| Steady frames pooled over runs | Frames | Mean ms | p95 ms | p99 ms | Max ms |
|---|---:|---:|---:|---:|---:|
| first 75 of each run excluded | 225 | 16.671 | 16.970 | 17.160 | 17.464 |

| Fixed updates per rendered frame | Mean | Run min–max | Max in a frame |
|---|---:|---:|---:|
| update ticks | 1.00 | 1.00–1.00 | 8 |

| Run | Frame GPU supported | Valid / attempted | Invalid | Command buffers | Yaw deg (travel) | Overflow max entries / dropped (frames sampled) |
|---|---|---:|---:|---:|---:|---:|
| 1 | True | 300 / 300 | 0 | 300 | 0.000 (0.000) | 0 / 0 (0) |

| Run | Input latency end event | Samples / steady frames | Max frames in flight | Clock mapping error ms |
|---|---|---:|---:|---:|
| run-1 | gpu-complete | 225 / 225 | 1 | 0.0002 |

| Render device counter | Steady per frame, mean over runs | Run min–max | Max in a frame | Run total, mean |
|---|---:|---:|---:|---:|
| bufferPartialWriteAllocations | 0.000 | 0.000–0.000 | 3 | 5.0 |
| bufferPartialWriteAllocatedBytes | 0.000 | 0.000–0.000 | 41943040 | 62914560.0 |
| bufferStagedPatches | 6.000 | 6.000–6.000 | 9 | 1938.0 |
| bufferStagedBytes | 15997681.351 | 15997681.351–15997681.351 | 36140776 | 4915862324.0 |
| bufferFullReplacements | 13.000 | 13.000–13.000 | 19 | 4163.0 |
| bufferMidFrameWaits | 0.000 | 0.000–0.000 | 0 | 0.0 |
| renderPasses | 3.000 | 3.000–3.000 | 3 | 900.0 |
| draws | 4.000 | 4.000–4.000 | 4 | 1200.0 |
| commandBufferErrors | 0.000 | 0.000–0.000 | 0 | 0.0 |
| skippedFrames | 0.000 | 0.000–0.000 | 0 | 0.0 |

| GPU process allocation peak | Mean MiB | Run min–max MiB |
|---|---:|---:|
| sampled at each frame end | 363.7 | 363.7–363.7 |
