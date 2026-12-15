| Measurement | Mean ms | Run min–max ms | One-sided 95% upper bound ms |
|---|---:|---:|---:|
| frame avg | 13.720 | 13.720–13.720 | n/a |
| frame p95 | 18.610 | 18.610–18.610 | n/a |
| frame p99 | 32.720 | 32.720–32.720 | n/a |
| steady frame avg | 13.300 | 13.300–13.300 | n/a |
| steady frame p95 | 18.550 | 18.550–18.550 | n/a |
| steady frame p99 | 19.410 | 19.410–19.410 | n/a |
| frame split INPUT | 0.002 | 0.002–0.002 | n/a |
| frame split UPDATE | 5.742 | 5.742–5.742 | n/a |
| frame split RENDER | 3.580 | 3.580–3.580 | n/a |
| frame split GPU | 3.222 | 3.222–3.222 | n/a |
| frame split Pacing | 0.000 | 0.000–0.000 | n/a |
| frame split Remainder | 1.177 | 1.177–1.177 | n/a |
| GPU frame commandBufferSpans | 3.222 | 3.222–3.222 | n/a |
| GPU frame envelope | 3.222 | 3.222–3.222 | n/a |
| input_to_present mean | 16.040 | 16.040–16.040 | n/a |
| input_to_present p99 | 23.955 | 23.955–23.955 | n/a |
| cursor_to_present mean | 7.616 | 7.616–7.616 | n/a |
| cursor_to_present p99 | 11.978 | 11.978–11.978 | n/a |
| frame_start_to_submit mean | 9.574 | 9.574–9.574 | n/a |
| frame_start_to_submit p99 | 11.455 | 11.455–11.455 | n/a |
| submit_to_present mean | 3.608 | 3.608–3.608 | n/a |
| submit_to_present p99 | 8.417 | 8.417–8.417 | n/a |
| presented_drawable_wait mean | 0.446 | 0.446–0.446 | n/a |
| presented_drawable_wait p99 | 3.454 | 3.454–3.454 | n/a |
| frame_cpu_work mean | 9.128 | 9.128–9.128 | n/a |
| frame_cpu_work p99 | 11.430 | 11.430–11.430 | n/a |

| Steady frames pooled over runs | Frames | Mean ms | p95 ms | p99 ms | Max ms |
|---|---:|---:|---:|---:|---:|
| first 75 of each run excluded | 225 | 13.303 | 18.554 | 19.409 | 26.008 |

| Fixed updates per rendered frame | Mean | Run min–max | Max in a frame |
|---|---:|---:|---:|
| update ticks | 0.80 | 0.80–0.80 | 6 |

| Run | Frame GPU supported | Valid / attempted | Invalid | Command buffers | Yaw deg (travel) | Overflow max entries / dropped (frames sampled) |
|---|---|---:|---:|---:|---:|---:|
| 1 | True | 300 / 300 | 0 | 300 | 0.000 (0.000) | 0 / 0 (0) |

| Run | Input latency end event | Samples / steady frames | Max frames in flight | Clock mapping error ms |
|---|---|---:|---:|---:|
| run-1 | gpu-complete | 225 / 225 | 0 | 0.0004 |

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
| sampled at each frame end | 199.9 | 199.9–199.9 |
