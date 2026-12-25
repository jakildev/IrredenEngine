| Measurement | Mean ms | Run min–max ms | One-sided 95% upper bound ms |
|---|---:|---:|---:|
| frame avg | 8.880 | 8.880–8.880 | n/a |
| frame p95 | 9.420 | 9.420–9.420 | n/a |
| frame p99 | 9.800 | 9.800–9.800 | n/a |
| steady frame avg | 8.840 | 8.840–8.840 | n/a |
| steady frame p95 | 9.260 | 9.260–9.260 | n/a |
| steady frame p99 | 9.620 | 9.620–9.620 | n/a |
| frame split INPUT | 0.000 | 0.000–0.000 | n/a |
| frame split UPDATE | 0.015 | 0.015–0.015 | n/a |
| frame split RENDER | 0.831 | 0.831–0.831 | n/a |
| frame split GPU | 7.766 | 7.766–7.766 | n/a |
| frame split Pacing | 0.001 | 0.001–0.001 | n/a |
| frame split Remainder | 0.263 | 0.263–0.263 | n/a |
| GPU frame commandBufferSpans | 7.766 | 7.766–7.766 | n/a |
| GPU frame envelope | 7.766 | 7.766–7.766 | n/a |
| input_to_present mean | 12.795 | 12.795–12.795 | n/a |
| input_to_present p99 | 18.239 | 18.239–18.239 | n/a |
| cursor_to_present mean | 8.661 | 8.661–8.661 | n/a |
| cursor_to_present p99 | 9.408 | 9.408–9.408 | n/a |
| frame_start_to_submit mean | 0.881 | 0.881–0.881 | n/a |
| frame_start_to_submit p99 | 1.037 | 1.037–1.037 | n/a |
| submit_to_present mean | 7.823 | 7.823–7.823 | n/a |
| submit_to_present p99 | 8.523 | 8.523–8.523 | n/a |

| Steady frames pooled over runs | Frames | Mean ms | p95 ms | p99 ms | Max ms |
|---|---:|---:|---:|---:|---:|
| first 75 of each run excluded | 225 | 8.836 | 9.255 | 9.624 | 10.071 |

| Fixed updates per rendered frame | Mean | Run min–max | Max in a frame |
|---|---:|---:|---:|
| update ticks | 0.50 | 0.50–0.50 | 1 |

| Run | Frame GPU supported | Valid / attempted | Invalid | Command buffers | Yaw deg (travel) | Overflow max entries / dropped (frames sampled) |
|---|---|---:|---:|---:|---:|---:|
| 1 | True | 300 / 300 | 0 | 300 | 45.000 (0.000) | 51719 / 0 (300) |

| Run | Input latency end event | Samples / steady frames | Max frames in flight | Efficiency-core starts | Start-core histogram | Clock mapping error ms |
|---|---|---:|---:|---:|---|---:|
| run-1 | gpu-complete | 225 / 225 | 0 | 0.00% (0-3) | 4=44 5=54 6=46 7=40 8=41 | 0.0004 |

| Render device counter | Steady per frame, mean over runs | Run min–max | Max in a frame | Run total, mean |
|---|---:|---:|---:|---:|
| bufferPartialWriteAllocations | 0.000 | 0.000–0.000 | 0 | 0.0 |
| bufferPartialWriteAllocatedBytes | 0.000 | 0.000–0.000 | 0 | 0.0 |
| bufferStagedPatches | 43.000 | 43.000–43.000 | 43 | 12900.0 |
| bufferStagedBytes | 16320.000 | 16320.000–16320.000 | 16320 | 4896000.0 |
| bufferStagedGpuCopies | 43.000 | 43.000–43.000 | 43 | 12900.0 |
| bufferStagedIndexBytes | 0.000 | 0.000–0.000 | 0 | 0.0 |
| bufferFullReplacements | 28.000 | 28.000–28.000 | 28 | 8400.0 |
| bufferMidFrameWaits | 0.000 | 0.000–0.000 | 0 | 0.0 |
| renderPasses | 5.000 | 5.000–5.000 | 5 | 1500.0 |
| draws | 11.000 | 11.000–11.000 | 11 | 3300.0 |
| commandBufferErrors | 0.000 | 0.000–0.000 | 0 | 0.0 |
| skippedFrames | 0.000 | 0.000–0.000 | 0 | 0.0 |

| GPU process allocation peak | Mean MiB | Run min–max MiB |
|---|---:|---:|
| sampled at each frame end | 741.2 | 741.2–741.2 |
