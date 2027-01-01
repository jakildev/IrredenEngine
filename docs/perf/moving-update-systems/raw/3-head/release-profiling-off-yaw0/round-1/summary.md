| Measurement | Mean ms | Run min–max ms | One-sided 95% upper bound ms |
|---|---:|---:|---:|
| frame avg | 13.670 | 13.670–13.670 | n/a |
| frame p95 | 16.300 | 16.300–16.300 | n/a |
| frame p99 | 16.810 | 16.810–16.810 | n/a |
| steady frame avg | 13.580 | 13.580–13.580 | n/a |
| steady frame p95 | 16.270 | 16.270–16.270 | n/a |
| steady frame p99 | 16.580 | 16.580–16.580 | n/a |
| frame split INPUT | 0.000 | 0.000–0.000 | n/a |
| frame split UPDATE | 0.026 | 0.026–0.026 | n/a |
| frame split RENDER | 4.563 | 4.563–4.563 | n/a |
| frame split GPU | 11.190 | 11.190–11.190 | n/a |
| frame split Pacing | 0.000 | 0.000–0.000 | n/a |
| frame split Remainder | -2.112 | -2.112–-2.112 | n/a |
| GPU frame commandBufferSpans | 11.190 | 11.190–11.190 | n/a |
| GPU frame envelope | 11.190 | 11.190–11.190 | n/a |
| input_to_present mean | 18.490 | 18.490–18.490 | n/a |
| input_to_present p99 | 33.192 | 33.192–33.192 | n/a |
| cursor_to_present mean | 15.985 | 15.985–15.985 | n/a |
| cursor_to_present p99 | 19.523 | 19.523–19.523 | n/a |
| frame_start_to_submit mean | 4.449 | 4.449–4.449 | n/a |
| frame_start_to_submit p99 | 7.658 | 7.658–7.658 | n/a |
| submit_to_present mean | 11.593 | 11.593–11.593 | n/a |
| submit_to_present p99 | 12.234 | 12.234–12.234 | n/a |

| Steady frames pooled over runs | Frames | Mean ms | p95 ms | p99 ms | Max ms |
|---|---:|---:|---:|---:|---:|
| first 75 of each run excluded | 225 | 13.578 | 16.268 | 16.584 | 16.904 |

| Fixed updates per rendered frame | Mean | Run min–max | Max in a frame |
|---|---:|---:|---:|
| update ticks | 0.80 | 0.80–0.80 | 1 |

| Run | Frame GPU supported | Valid / attempted | Invalid | Command buffers | Yaw deg (travel) | Overflow max entries / dropped (frames sampled) |
|---|---|---:|---:|---:|---:|---:|
| 1 | True | 300 / 300 | 0 | 300 | 0.000 (0.000) | 0 / 0 (0) |

| Run | Input latency end event | Samples / steady frames | Max frames in flight | Efficiency-core starts | Start-core histogram | Clock mapping error ms |
|---|---|---:|---:|---:|---|---:|
| run-1 | gpu-complete | 225 / 225 | 1 | 5.78% (0-3) | 0=3 1=2 2=3 3=5 9=202 10=4 12=6 | 0.0001 |

| Render device counter | Steady per frame, mean over runs | Run min–max | Max in a frame | Run total, mean |
|---|---:|---:|---:|---:|
| bufferPartialWriteAllocations | 0.000 | 0.000–0.000 | 0 | 0.0 |
| bufferPartialWriteAllocatedBytes | 0.000 | 0.000–0.000 | 0 | 0.0 |
| bufferStagedPatches | 5.124 | 5.124–5.124 | 8 | 1528.0 |
| bufferStagedBytes | 118720.960 | 118720.960–118720.960 | 2128572 | 27895416.0 |
| bufferStagedGpuCopies | 5.124 | 5.124–5.124 | 8 | 1528.0 |
| bufferStagedIndexBytes | 0.000 | 0.000–0.000 | 0 | 0.0 |
| bufferFullReplacements | 13.151 | 13.151–13.151 | 19 | 3934.0 |
| bufferMidFrameWaits | 0.000 | 0.000–0.000 | 0 | 0.0 |
| renderPasses | 3.000 | 3.000–3.000 | 3 | 900.0 |
| draws | 4.000 | 4.000–4.000 | 4 | 1200.0 |
| commandBufferErrors | 0.000 | 0.000–0.000 | 0 | 0.0 |
| skippedFrames | 0.000 | 0.000–0.000 | 0 | 0.0 |

| GPU process allocation peak | Mean MiB | Run min–max MiB |
|---|---:|---:|
| sampled at each frame end | 319.6 | 319.6–319.6 |
