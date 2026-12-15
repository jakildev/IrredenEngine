| Measurement | Mean ms | Run min–max ms | One-sided 95% upper bound ms |
|---|---:|---:|---:|
| frame avg | 13.410 | 13.410–13.410 | n/a |
| frame p95 | 15.360 | 15.360–15.360 | n/a |
| frame p99 | 32.810 | 32.810–32.810 | n/a |
| steady frame avg | 12.830 | 12.830–12.830 | n/a |
| steady frame p95 | 15.040 | 15.040–15.040 | n/a |
| steady frame p99 | 18.630 | 18.630–18.630 | n/a |
| frame split INPUT | 0.002 | 0.002–0.002 | n/a |
| frame split UPDATE | 5.837 | 5.837–5.837 | n/a |
| frame split RENDER | 3.537 | 3.537–3.537 | n/a |
| frame split GPU | 2.746 | 2.746–2.746 | n/a |
| frame split Pacing | 0.376 | 0.376–0.376 | n/a |
| frame split Remainder | 0.914 | 0.914–0.914 | n/a |
| GPU frame commandBufferSpans | 2.746 | 2.746–2.746 | n/a |
| GPU frame envelope | 2.746 | 2.746–2.746 | n/a |
| input_to_present mean | 15.511 | 15.511–15.511 | n/a |
| input_to_present p99 | 22.042 | 22.042–22.042 | n/a |
| cursor_to_present mean | 6.694 | 6.694–6.694 | n/a |
| cursor_to_present p99 | 10.668 | 10.668–10.668 | n/a |
| frame_start_to_submit mean | 9.100 | 9.100–9.100 | n/a |
| frame_start_to_submit p99 | 11.422 | 11.422–11.422 | n/a |
| submit_to_present mean | 3.189 | 3.189–3.189 | n/a |
| submit_to_present p99 | 7.134 | 7.134–7.134 | n/a |

| Steady frames pooled over runs | Frames | Mean ms | p95 ms | p99 ms | Max ms |
|---|---:|---:|---:|---:|---:|
| first 75 of each run excluded | 225 | 12.832 | 15.037 | 18.626 | 18.907 |

| Fixed updates per rendered frame | Mean | Run min–max | Max in a frame |
|---|---:|---:|---:|
| update ticks | 0.80 | 0.80–0.80 | 5 |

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
| sampled at each frame end | 187.8 | 187.8–187.8 |
