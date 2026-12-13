| Measurement | Mean ms | Run min–max ms | One-sided 95% upper bound ms |
|---|---:|---:|---:|
| frame avg | 166.050 | 166.050–166.050 | n/a |
| frame p95 | 173.210 | 173.210–173.210 | n/a |
| frame p99 | 186.290 | 186.290–186.290 | n/a |
| steady frame avg | 164.690 | 164.690–164.690 | n/a |
| steady frame p95 | 172.570 | 172.570–172.570 | n/a |
| steady frame p99 | 180.010 | 180.010–180.010 | n/a |
| frame split INPUT | 0.014 | 0.014–0.014 | n/a |
| frame split UPDATE | 142.947 | 142.947–142.947 | n/a |
| frame split RENDER | 8.194 | 8.194–8.194 | n/a |
| frame split GPU | 13.153 | 13.153–13.153 | n/a |
| frame split Pacing | 0.000 | 0.000–0.000 | n/a |
| frame split Remainder | 1.741 | 1.741–1.741 | n/a |
| GPU frame commandBufferSpans | 13.153 | 13.153–13.153 | n/a |
| GPU frame envelope | 13.153 | 13.153–13.153 | n/a |
| input_to_present mean | 39.491 | 39.491–39.491 | n/a |
| input_to_present p99 | 45.146 | 45.146–45.146 | n/a |
| cursor_to_present mean | 21.706 | 21.706–21.706 | n/a |
| cursor_to_present p99 | 27.818 | 27.818–27.818 | n/a |
| frame_start_to_submit mean | 150.952 | 150.952–150.952 | n/a |
| frame_start_to_submit p99 | 166.684 | 166.684–166.684 | n/a |
| submit_to_present mean | 13.584 | 13.584–13.584 | n/a |
| submit_to_present p99 | 19.735 | 19.735–19.735 | n/a |

| Steady frames pooled over runs | Frames | Mean ms | p95 ms | p99 ms | Max ms |
|---|---:|---:|---:|---:|---:|
| first 75 of each run excluded | 225 | 164.691 | 172.570 | 180.012 | 189.282 |

| Fixed updates per rendered frame | Mean | Run min–max | Max in a frame |
|---|---:|---:|---:|
| update ticks | 8.00 | 8.00–8.00 | 8 |

| Run | Frame GPU supported | Valid / attempted | Invalid | Command buffers | Yaw deg (travel) | Overflow max entries / dropped (frames sampled) |
|---|---|---:|---:|---:|---:|---:|
| 1 | True | 300 / 300 | 0 | 300 | 0.000 (0.000) | 0 / 0 (0) |

| Run | Input latency end event | Samples / steady frames | Max frames in flight | Clock mapping error ms |
|---|---|---:|---:|---:|
| run-1 | gpu-complete | 225 / 225 | 0 | 0.0005 |

| Render device counter | Steady per frame, mean over runs | Run min–max | Max in a frame | Run total, mean |
|---|---:|---:|---:|---:|
| bufferPartialWriteAllocations | 0.000 | 0.000–0.000 | 3 | 5.0 |
| bufferPartialWriteAllocatedBytes | 0.000 | 0.000–0.000 | 41943040 | 62914560.0 |
| bufferStagedPatches | 6.000 | 6.000–6.000 | 9 | 1803.0 |
| bufferStagedBytes | 15998103.751 | 15998103.751–15998103.751 | 36140776 | 4819788168.0 |
| bufferFullReplacements | 13.000 | 13.000–13.000 | 13 | 3900.0 |
| bufferMidFrameWaits | 0.000 | 0.000–0.000 | 0 | 0.0 |
| renderPasses | 3.000 | 3.000–3.000 | 3 | 900.0 |
| draws | 4.000 | 4.000–4.000 | 4 | 1200.0 |
| commandBufferErrors | 0.000 | 0.000–0.000 | 0 | 0.0 |
| skippedFrames | 0.000 | 0.000–0.000 | 0 | 0.0 |

| GPU process allocation peak | Mean MiB | Run min–max MiB |
|---|---:|---:|
| sampled at each frame end | 334.1 | 334.1–334.1 |
