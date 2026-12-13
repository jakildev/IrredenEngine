| Measurement | Mean ms | Run min–max ms | One-sided 95% upper bound ms |
|---|---:|---:|---:|
| frame avg | 10.190 | 10.190–10.190 | n/a |
| frame p95 | 10.930 | 10.930–10.930 | n/a |
| frame p99 | 23.950 | 23.950–23.950 | n/a |
| steady frame avg | 9.790 | 9.790–9.790 | n/a |
| steady frame p95 | 10.930 | 10.930–10.930 | n/a |
| steady frame p99 | 11.150 | 11.150–11.150 | n/a |
| frame split INPUT | 0.001 | 0.001–0.001 | n/a |
| frame split UPDATE | 4.224 | 4.224–4.224 | n/a |
| frame split RENDER | 3.537 | 3.537–3.537 | n/a |
| frame split GPU | 4.439 | 4.439–4.439 | n/a |
| frame split Pacing | 1.619 | 1.619–1.619 | n/a |
| frame split Remainder | -3.628 | -3.628–-3.628 | n/a |
| GPU frame commandBufferSpans | 4.439 | 4.439–4.439 | n/a |
| GPU frame envelope | 4.439 | 4.439–4.439 | n/a |
| input_to_present mean | 17.142 | 17.142–17.142 | n/a |
| input_to_present p99 | 24.928 | 24.928–24.928 | n/a |
| cursor_to_present mean | 8.763 | 8.763–8.763 | n/a |
| cursor_to_present p99 | 14.192 | 14.192–14.192 | n/a |
| frame_start_to_submit mean | 8.150 | 8.150–8.150 | n/a |
| frame_start_to_submit p99 | 11.123 | 11.123–11.123 | n/a |
| submit_to_present mean | 4.697 | 4.697–4.697 | n/a |
| submit_to_present p99 | 7.385 | 7.385–7.385 | n/a |

| Steady frames pooled over runs | Frames | Mean ms | p95 ms | p99 ms | Max ms |
|---|---:|---:|---:|---:|---:|
| first 75 of each run excluded | 225 | 9.792 | 10.931 | 11.147 | 11.478 |

| Fixed updates per rendered frame | Mean | Run min–max | Max in a frame |
|---|---:|---:|---:|
| update ticks | 0.60 | 0.60–0.60 | 5 |

| Run | Frame GPU supported | Valid / attempted | Invalid | Command buffers | Yaw deg (travel) | Overflow max entries / dropped (frames sampled) |
|---|---|---:|---:|---:|---:|---:|
| 1 | True | 300 / 300 | 0 | 300 | 0.000 (0.000) | 0 / 0 (0) |

| Run | Input latency end event | Samples / steady frames | Max frames in flight | Clock mapping error ms |
|---|---|---:|---:|---:|
| run-1 | gpu-complete | 225 / 225 | 1 | 0.0004 |

| Render device counter | Steady per frame, mean over runs | Run min–max | Max in a frame | Run total, mean |
|---|---:|---:|---:|---:|
| bufferPartialWriteAllocations | 0.000 | 0.000–0.000 | 1 | 1.0 |
| bufferPartialWriteAllocatedBytes | 0.000 | 0.000–0.000 | 4194304 | 4194304.0 |
| bufferStagedPatches | 4.827 | 4.827–4.827 | 6 | 1446.0 |
| bufferStagedBytes | 866977.440 | 866977.440–866977.440 | 2097316 | 257996064.0 |
| bufferFullReplacements | 17.849 | 17.849–17.849 | 22 | 5346.0 |
| bufferMidFrameWaits | 0.000 | 0.000–0.000 | 0 | 0.0 |
| renderPasses | 3.000 | 3.000–3.000 | 3 | 900.0 |
| draws | 4.000 | 4.000–4.000 | 4 | 1200.0 |
| commandBufferErrors | 0.000 | 0.000–0.000 | 0 | 0.0 |
| skippedFrames | 0.000 | 0.000–0.000 | 0 | 0.0 |

| GPU process allocation peak | Mean MiB | Run min–max MiB |
|---|---:|---:|
| sampled at each frame end | 219.9 | 219.9–219.9 |
