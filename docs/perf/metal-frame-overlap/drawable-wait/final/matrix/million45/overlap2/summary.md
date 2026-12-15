| Measurement | Mean ms | Run min–max ms | One-sided 95% upper bound ms |
|---|---:|---:|---:|
| frame avg | 10.130 | 10.130–10.130 | n/a |
| frame p95 | 11.140 | 11.140–11.140 | n/a |
| frame p99 | 11.470 | 11.470–11.470 | n/a |
| steady frame avg | 10.310 | 10.310–10.310 | n/a |
| steady frame p95 | 11.210 | 11.210–11.210 | n/a |
| steady frame p99 | 11.440 | 11.440–11.440 | n/a |
| frame split INPUT | 0.002 | 0.002–0.002 | n/a |
| frame split UPDATE | 0.027 | 0.027–0.027 | n/a |
| frame split RENDER | 1.979 | 1.979–1.979 | n/a |
| frame split GPU | 8.989 | 8.989–8.989 | n/a |
| frame split Pacing | 0.000 | 0.000–0.000 | n/a |
| frame split Remainder | -0.863 | -0.863–-0.863 | n/a |
| GPU frame commandBufferSpans | 8.989 | 8.989–8.989 | n/a |
| GPU frame envelope | 8.989 | 8.989–8.989 | n/a |
| input_to_present mean | 15.453 | 15.453–15.453 | n/a |
| input_to_present p99 | 24.104 | 24.104–24.104 | n/a |
| cursor_to_present mean | 11.519 | 11.519–11.519 | n/a |
| cursor_to_present p99 | 13.430 | 13.430–13.430 | n/a |
| frame_start_to_submit mean | 2.397 | 2.397–2.397 | n/a |
| frame_start_to_submit p99 | 3.670 | 3.670–3.670 | n/a |
| submit_to_present mean | 9.200 | 9.200–9.200 | n/a |
| submit_to_present p99 | 10.268 | 10.268–10.268 | n/a |

| Steady frames pooled over runs | Frames | Mean ms | p95 ms | p99 ms | Max ms |
|---|---:|---:|---:|---:|---:|
| first 75 of each run excluded | 225 | 10.310 | 11.205 | 11.439 | 11.503 |

| Fixed updates per rendered frame | Mean | Run min–max | Max in a frame |
|---|---:|---:|---:|
| update ticks | 0.60 | 0.60–0.60 | 1 |

| Run | Frame GPU supported | Valid / attempted | Invalid | Command buffers | Yaw deg (travel) | Overflow max entries / dropped (frames sampled) |
|---|---|---:|---:|---:|---:|---:|
| 1 | True | 300 / 300 | 0 | 300 | 58.310 (0.000) | 58515 / 0 (299) |

| Run | Input latency end event | Samples / steady frames | Max frames in flight | Clock mapping error ms |
|---|---|---:|---:|---:|
| run-1 | gpu-complete | 224 / 225 | 1 | 0.0003 |

| Render device counter | Steady per frame, mean over runs | Run min–max | Max in a frame | Run total, mean |
|---|---:|---:|---:|---:|
| bufferPartialWriteAllocations | 0.000 | 0.000–0.000 | 0 | 0.0 |
| bufferPartialWriteAllocatedBytes | 0.000 | 0.000–0.000 | 0 | 0.0 |
| bufferStagedPatches | 45.618 | 45.618–45.618 | 46 | 13682.0 |
| bufferStagedBytes | 2012960.658 | 2012960.658–2012960.658 | 2129116 | 597638368.0 |
| bufferFullReplacements | 32.062 | 32.062–32.062 | 35 | 9648.0 |
| bufferMidFrameWaits | 0.000 | 0.000–0.000 | 0 | 0.0 |
| renderPasses | 5.000 | 5.000–5.000 | 5 | 1500.0 |
| draws | 11.000 | 11.000–11.000 | 11 | 3300.0 |
| commandBufferErrors | 0.000 | 0.000–0.000 | 0 | 0.0 |
| skippedFrames | 0.000 | 0.000–0.000 | 0 | 0.0 |

| GPU process allocation peak | Mean MiB | Run min–max MiB |
|---|---:|---:|
| sampled at each frame end | 755.4 | 755.4–755.4 |
