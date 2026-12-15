| Measurement | Mean ms | Run min–max ms | One-sided 95% upper bound ms |
|---|---:|---:|---:|
| frame avg | 9.810 | 9.810–9.810 | n/a |
| frame p95 | 10.570 | 10.570–10.570 | n/a |
| frame p99 | 10.850 | 10.850–10.850 | n/a |
| steady frame avg | 9.830 | 9.830–9.830 | n/a |
| steady frame p95 | 10.590 | 10.590–10.590 | n/a |
| steady frame p99 | 10.850 | 10.850–10.850 | n/a |
| frame split INPUT | 0.001 | 0.001–0.001 | n/a |
| frame split UPDATE | 0.009 | 0.009–0.009 | n/a |
| frame split RENDER | 0.654 | 0.654–0.654 | n/a |
| frame split GPU | 8.904 | 8.904–8.904 | n/a |
| frame split Pacing | 0.000 | 0.000–0.000 | n/a |
| frame split Remainder | 0.241 | 0.241–0.241 | n/a |
| GPU frame commandBufferSpans | 8.904 | 8.904–8.904 | n/a |
| GPU frame envelope | 8.904 | 8.904–8.904 | n/a |
| input_to_present mean | 13.686 | 13.686–13.686 | n/a |
| input_to_present p99 | 20.884 | 20.884–20.884 | n/a |
| cursor_to_present mean | 9.650 | 9.650–9.650 | n/a |
| cursor_to_present p99 | 10.695 | 10.695–10.695 | n/a |
| frame_start_to_submit mean | 0.676 | 0.676–0.676 | n/a |
| frame_start_to_submit p99 | 0.859 | 0.859–0.859 | n/a |
| submit_to_present mean | 8.993 | 8.993–8.993 | n/a |
| submit_to_present p99 | 10.049 | 10.049–10.049 | n/a |

| Steady frames pooled over runs | Frames | Mean ms | p95 ms | p99 ms | Max ms |
|---|---:|---:|---:|---:|---:|
| first 75 of each run excluded | 225 | 9.833 | 10.593 | 10.854 | 11.229 |

| Fixed updates per rendered frame | Mean | Run min–max | Max in a frame |
|---|---:|---:|---:|
| update ticks | 0.60 | 0.60–0.60 | 1 |

| Run | Frame GPU supported | Valid / attempted | Invalid | Command buffers | Yaw deg (travel) | Overflow max entries / dropped (frames sampled) |
|---|---|---:|---:|---:|---:|---:|
| 1 | True | 300 / 300 | 0 | 300 | 58.310 (0.000) | 58515 / 0 (300) |

| Run | Input latency end event | Samples / steady frames | Max frames in flight | Clock mapping error ms |
|---|---|---:|---:|---:|
| run-1 | gpu-complete | 224 / 225 | 0 | 0.0002 |

| Render device counter | Steady per frame, mean over runs | Run min–max | Max in a frame | Run total, mean |
|---|---:|---:|---:|---:|
| bufferPartialWriteAllocations | 0.000 | 0.000–0.000 | 0 | 0.0 |
| bufferPartialWriteAllocatedBytes | 0.000 | 0.000–0.000 | 0 | 0.0 |
| bufferStagedPatches | 43.000 | 43.000–43.000 | 43 | 12900.0 |
| bufferStagedBytes | 16320.000 | 16320.000–16320.000 | 16320 | 4896000.0 |
| bufferFullReplacements | 28.000 | 28.000–28.000 | 28 | 8400.0 |
| bufferMidFrameWaits | 0.000 | 0.000–0.000 | 0 | 0.0 |
| renderPasses | 5.000 | 5.000–5.000 | 5 | 1500.0 |
| draws | 11.000 | 11.000–11.000 | 11 | 3300.0 |
| commandBufferErrors | 0.000 | 0.000–0.000 | 0 | 0.0 |
| skippedFrames | 0.000 | 0.000–0.000 | 0 | 0.0 |

| GPU process allocation peak | Mean MiB | Run min–max MiB |
|---|---:|---:|
| sampled at each frame end | 755.4 | 755.4–755.4 |
