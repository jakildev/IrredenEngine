| Measurement | Mean ms | Run min–max ms | One-sided 95% upper bound ms |
|---|---:|---:|---:|
| frame avg | 14.120 | 14.120–14.120 | n/a |
| frame p95 | 19.450 | 19.450–19.450 | n/a |
| frame p99 | 28.130 | 28.130–28.130 | n/a |
| steady frame avg | 13.780 | 13.780–13.780 | n/a |
| steady frame p95 | 19.350 | 19.350–19.350 | n/a |
| steady frame p99 | 21.410 | 21.410–21.410 | n/a |
| frame split INPUT | 0.002 | 0.002–0.002 | n/a |
| frame split UPDATE | 6.047 | 6.047–6.047 | n/a |
| frame split RENDER | 3.522 | 3.522–3.522 | n/a |
| frame split GPU | 3.423 | 3.423–3.423 | n/a |
| frame split Pacing | 0.288 | 0.288–0.288 | n/a |
| frame split Remainder | 0.833 | 0.833–0.833 | n/a |
| GPU frame commandBufferSpans | 3.423 | 3.423–3.423 | n/a |
| GPU frame envelope | 3.423 | 3.423–3.423 | n/a |
| input_to_present mean | 15.877 | 15.877–15.877 | n/a |
| input_to_present p99 | 22.871 | 22.871–22.871 | n/a |
| cursor_to_present mean | 7.424 | 7.424–7.424 | n/a |
| cursor_to_present p99 | 12.374 | 12.374–12.374 | n/a |
| frame_start_to_submit mean | 9.430 | 9.430–9.430 | n/a |
| frame_start_to_submit p99 | 17.675 | 17.675–17.675 | n/a |
| submit_to_present mean | 3.927 | 3.927–3.927 | n/a |
| submit_to_present p99 | 8.672 | 8.672–8.672 | n/a |

| Steady frames pooled over runs | Frames | Mean ms | p95 ms | p99 ms | Max ms |
|---|---:|---:|---:|---:|---:|
| first 75 of each run excluded | 225 | 13.779 | 19.347 | 21.415 | 22.253 |

| Fixed updates per rendered frame | Mean | Run min–max | Max in a frame |
|---|---:|---:|---:|
| update ticks | 0.80 | 0.80–0.80 | 5 |

| Run | Frame GPU supported | Valid / attempted | Invalid | Command buffers | Yaw deg (travel) | Overflow max entries / dropped (frames sampled) |
|---|---|---:|---:|---:|---:|---:|
| 1 | True | 300 / 300 | 0 | 300 | 0.000 (0.000) | 0 / 0 (0) |

| Run | Input latency end event | Samples / steady frames | Max frames in flight | Clock mapping error ms |
|---|---|---:|---:|---:|
| run-1 | gpu-complete | 225 / 225 | 0 | 0.0005 |

| Render device counter | Steady per frame, mean over runs | Run min–max | Max in a frame | Run total, mean |
|---|---:|---:|---:|---:|
| bufferPartialWriteAllocations | 0.000 | 0.000–0.000 | 1 | 1.0 |
| bufferPartialWriteAllocatedBytes | 0.000 | 0.000–0.000 | 4194304 | 4194304.0 |
| bufferStagedPatches | 4.000 | 4.000–4.000 | 4 | 1200.0 |
| bufferStagedBytes | 148.000 | 148.000–148.000 | 148 | 44400.0 |
| bufferFullReplacements | 15.000 | 15.000–15.000 | 18 | 4503.0 |
| bufferMidFrameWaits | 0.000 | 0.000–0.000 | 0 | 0.0 |
| renderPasses | 3.000 | 3.000–3.000 | 3 | 900.0 |
| draws | 4.000 | 4.000–4.000 | 4 | 1200.0 |
| commandBufferErrors | 0.000 | 0.000–0.000 | 0 | 0.0 |
| skippedFrames | 0.000 | 0.000–0.000 | 0 | 0.0 |

| GPU process allocation peak | Mean MiB | Run min–max MiB |
|---|---:|---:|
| sampled at each frame end | 188.2 | 188.2–188.2 |
