| Measurement | Mean ms | Run min–max ms | One-sided 95% upper bound ms |
|---|---:|---:|---:|
| frame avg | 14.010 | 14.010–14.010 | n/a |
| frame p95 | 19.120 | 19.120–19.120 | n/a |
| frame p99 | 33.660 | 33.660–33.660 | n/a |
| steady frame avg | 13.510 | 13.510–13.510 | n/a |
| steady frame p95 | 17.840 | 17.840–17.840 | n/a |
| steady frame p99 | 19.840 | 19.840–19.840 | n/a |
| frame split INPUT | 0.002 | 0.002–0.002 | n/a |
| frame split UPDATE | 6.121 | 6.121–6.121 | n/a |
| frame split RENDER | 3.560 | 3.560–3.560 | n/a |
| frame split GPU | 3.050 | 3.050–3.050 | n/a |
| frame split Pacing | 0.344 | 0.344–0.344 | n/a |
| frame split Remainder | 0.931 | 0.931–0.931 | n/a |
| GPU frame commandBufferSpans | 3.050 | 3.050–3.050 | n/a |
| GPU frame envelope | 3.050 | 3.050–3.050 | n/a |
| input_to_present mean | 15.635 | 15.635–15.635 | n/a |
| input_to_present p99 | 22.996 | 22.996–22.996 | n/a |
| cursor_to_present mean | 7.112 | 7.112–7.112 | n/a |
| cursor_to_present p99 | 12.190 | 12.190–12.190 | n/a |
| frame_start_to_submit mean | 9.455 | 9.455–9.455 | n/a |
| frame_start_to_submit p99 | 12.280 | 12.280–12.280 | n/a |
| submit_to_present mean | 3.575 | 3.575–3.575 | n/a |
| submit_to_present p99 | 8.544 | 8.544–8.544 | n/a |

| Steady frames pooled over runs | Frames | Mean ms | p95 ms | p99 ms | Max ms |
|---|---:|---:|---:|---:|---:|
| first 75 of each run excluded | 225 | 13.515 | 17.844 | 19.836 | 26.545 |

| Fixed updates per rendered frame | Mean | Run min–max | Max in a frame |
|---|---:|---:|---:|
| update ticks | 0.80 | 0.80–0.80 | 6 |

| Run | Frame GPU supported | Valid / attempted | Invalid | Command buffers | Yaw deg (travel) | Overflow max entries / dropped (frames sampled) |
|---|---|---:|---:|---:|---:|---:|
| 1 | True | 300 / 300 | 0 | 300 | 0.000 (0.000) | 0 / 0 (0) |

| Run | Input latency end event | Samples / steady frames | Max frames in flight | Clock mapping error ms |
|---|---|---:|---:|---:|
| run-1 | gpu-complete | 225 / 225 | 0 | 0.0006 |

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
| sampled at each frame end | 186.0 | 186.0–186.0 |
