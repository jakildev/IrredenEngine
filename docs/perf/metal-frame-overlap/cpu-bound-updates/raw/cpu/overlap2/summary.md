| Measurement | Mean ms | Run min–max ms | One-sided 95% upper bound ms |
|---|---:|---:|---:|
| frame avg | 10.080 | 10.080–10.080 | n/a |
| frame p95 | 10.470 | 10.470–10.470 | n/a |
| frame p99 | 16.950 | 16.950–16.950 | n/a |
| steady frame avg | 9.610 | 9.610–9.610 | n/a |
| steady frame p95 | 10.390 | 10.390–10.390 | n/a |
| steady frame p99 | 10.640 | 10.640–10.640 | n/a |
| frame split INPUT | 0.001 | 0.001–0.001 | n/a |
| frame split UPDATE | 4.084 | 4.084–4.084 | n/a |
| frame split RENDER | 3.476 | 3.476–3.476 | n/a |
| frame split GPU | 4.199 | 4.199–4.199 | n/a |
| frame split Pacing | 1.744 | 1.744–1.744 | n/a |
| frame split Remainder | -3.424 | -3.424–-3.424 | n/a |
| GPU frame commandBufferSpans | 4.199 | 4.199–4.199 | n/a |
| GPU frame envelope | 4.199 | 4.199–4.199 | n/a |
| input_to_present mean | 16.689 | 16.689–16.689 | n/a |
| input_to_present p99 | 21.414 | 21.414–21.414 | n/a |
| cursor_to_present mean | 8.500 | 8.500–8.500 | n/a |
| cursor_to_present p99 | 11.278 | 11.278–11.278 | n/a |
| frame_start_to_submit mean | 7.837 | 7.837–7.837 | n/a |
| frame_start_to_submit p99 | 10.625 | 10.625–10.625 | n/a |
| submit_to_present mean | 4.539 | 4.539–4.539 | n/a |
| submit_to_present p99 | 6.000 | 6.000–6.000 | n/a |

| Steady frames pooled over runs | Frames | Mean ms | p95 ms | p99 ms | Max ms |
|---|---:|---:|---:|---:|---:|
| first 75 of each run excluded | 225 | 9.609 | 10.393 | 10.637 | 10.672 |

| Fixed updates per rendered frame | Mean | Run min–max | Max in a frame |
|---|---:|---:|---:|
| update ticks | 0.60 | 0.60–0.60 | 6 |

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
| bufferStagedPatches | 4.853 | 4.853–4.853 | 6 | 1450.0 |
| bufferStagedBytes | 894939.680 | 894939.680–894939.680 | 2097316 | 262190400.0 |
| bufferFullReplacements | 17.987 | 17.987–17.987 | 22 | 5357.0 |
| bufferMidFrameWaits | 0.000 | 0.000–0.000 | 0 | 0.0 |
| renderPasses | 3.000 | 3.000–3.000 | 3 | 900.0 |
| draws | 4.000 | 4.000–4.000 | 4 | 1200.0 |
| commandBufferErrors | 0.000 | 0.000–0.000 | 0 | 0.0 |
| skippedFrames | 0.000 | 0.000–0.000 | 0 | 0.0 |

| GPU process allocation peak | Mean MiB | Run min–max MiB |
|---|---:|---:|
| sampled at each frame end | 219.9 | 219.9–219.9 |
