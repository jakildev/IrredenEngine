| Measurement | Mean ms | Run min–max ms | One-sided 95% upper bound ms |
|---|---:|---:|---:|
| frame avg | 13.180 | 13.180–13.180 | n/a |
| frame p95 | 19.770 | 19.770–19.770 | n/a |
| frame p99 | 32.260 | 32.260–32.260 | n/a |
| steady frame avg | 12.890 | 12.890–12.890 | n/a |
| steady frame p95 | 19.430 | 19.430–19.430 | n/a |
| steady frame p99 | 22.010 | 22.010–22.010 | n/a |
| frame split INPUT | 0.001 | 0.001–0.001 | n/a |
| frame split UPDATE | 5.686 | 5.686–5.686 | n/a |
| frame split RENDER | 3.539 | 3.539–3.539 | n/a |
| frame split GPU | 3.122 | 3.122–3.122 | n/a |
| frame split Pacing | 0.000 | 0.000–0.000 | n/a |
| frame split Remainder | 0.832 | 0.832–0.832 | n/a |
| GPU frame commandBufferSpans | 3.122 | 3.122–3.122 | n/a |
| GPU frame envelope | 3.122 | 3.122–3.122 | n/a |
| input_to_present mean | 15.977 | 15.977–15.977 | n/a |
| input_to_present p99 | 22.687 | 22.687–22.687 | n/a |
| cursor_to_present mean | 7.204 | 7.204–7.204 | n/a |
| cursor_to_present p99 | 12.325 | 12.325–12.325 | n/a |
| frame_start_to_submit mean | 9.095 | 9.095–9.095 | n/a |
| frame_start_to_submit p99 | 18.436 | 18.436–18.436 | n/a |
| submit_to_present mean | 3.660 | 3.660–3.660 | n/a |
| submit_to_present p99 | 8.551 | 8.551–8.551 | n/a |

| Steady frames pooled over runs | Frames | Mean ms | p95 ms | p99 ms | Max ms |
|---|---:|---:|---:|---:|---:|
| first 75 of each run excluded | 225 | 12.893 | 19.435 | 22.006 | 27.974 |

| Fixed updates per rendered frame | Mean | Run min–max | Max in a frame |
|---|---:|---:|---:|
| update ticks | 0.80 | 0.80–0.80 | 6 |

| Run | Frame GPU supported | Valid / attempted | Invalid | Command buffers | Yaw deg (travel) | Overflow max entries / dropped (frames sampled) |
|---|---|---:|---:|---:|---:|---:|
| 1 | True | 300 / 300 | 0 | 300 | 0.000 (0.000) | 0 / 0 (0) |

| Run | Input latency end event | Samples / steady frames | Max frames in flight | Clock mapping error ms |
|---|---|---:|---:|---:|
| run-1 | gpu-complete | 225 / 225 | 0 | 0.0003 |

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
| sampled at each frame end | 213.9 | 213.9–213.9 |
