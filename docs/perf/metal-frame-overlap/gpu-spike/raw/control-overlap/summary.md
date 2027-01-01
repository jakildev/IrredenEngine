| Measurement | Mean ms | Run min–max ms | One-sided 95% upper bound ms |
|---|---:|---:|---:|
| frame avg | 16.680 | 16.680–16.680 | n/a |
| frame p95 | 30.620 | 30.620–30.620 | n/a |
| frame p99 | 209.370 | 209.370–209.370 | n/a |
| steady frame avg | 17.970 | 17.970–17.970 | n/a |
| steady frame p95 | 32.650 | 32.650–32.650 | n/a |
| steady frame p99 | 209.370 | 209.370–209.370 | n/a |
| frame split INPUT | 0.000 | 0.000–0.000 | n/a |
| frame split UPDATE | 0.037 | 0.037–0.037 | n/a |
| frame split RENDER | 4.151 | 4.151–4.151 | n/a |
| frame split GPU | 10.680 | 10.680–10.680 | n/a |
| frame split Pacing | 0.000 | 0.000–0.000 | n/a |
| frame split Remainder | 1.809 | 1.809–1.809 | n/a |
| GPU frame commandBufferSpans | 10.680 | 10.680–10.680 | n/a |
| GPU frame envelope | 10.680 | 10.680–10.680 | n/a |
| input_to_present mean | 22.786 | 22.786–22.786 | n/a |
| input_to_present p99 | 215.113 | 215.113–215.113 | n/a |
| cursor_to_present mean | 20.468 | 20.468–20.468 | n/a |
| cursor_to_present p99 | 215.075 | 215.075–215.075 | n/a |
| frame_start_to_submit mean | 6.874 | 6.874–6.874 | n/a |
| frame_start_to_submit p99 | 200.702 | 200.702–200.702 | n/a |
| submit_to_present mean | 13.689 | 13.689–13.689 | n/a |
| submit_to_present p99 | 209.024 | 209.024–209.024 | n/a |

| Steady frames pooled over runs | Frames | Mean ms | p95 ms | p99 ms | Max ms |
|---|---:|---:|---:|---:|---:|
| first 75 of each run excluded | 225 | 17.973 | 32.647 | 209.370 | 212.568 |

| Fixed updates per rendered frame | Mean | Run min–max | Max in a frame |
|---|---:|---:|---:|
| update ticks | 0.90 | 0.90–0.90 | 8 |

| Run | Frame GPU supported | Valid / attempted | Invalid | Command buffers | Yaw deg (travel) | Overflow max entries / dropped (frames sampled) |
|---|---|---:|---:|---:|---:|---:|
| 1 | True | 300 / 300 | 0 | 300 | 0.000 (0.000) | 0 / 0 (0) |

| Run | Input latency end event | Samples / steady frames | Max frames in flight | Efficiency-core starts | Start-core histogram | Clock mapping error ms |
|---|---|---:|---:|---:|---|---:|
| run-1 | gpu-complete | 225 / 225 | 1 | 18.22% (0-3) | 0=13 1=8 2=6 3=14 9=92 10=20 11=7 12=65 | 0.0004 |

| Render device counter | Steady per frame, mean over runs | Run min–max | Max in a frame | Run total, mean |
|---|---:|---:|---:|---:|
| bufferPartialWriteAllocations | 0.000 | 0.000–0.000 | 0 | 0.0 |
| bufferPartialWriteAllocatedBytes | 0.000 | 0.000–0.000 | 0 | 0.0 |
| bufferStagedPatches | 5.040 | 5.040–5.040 | 8 | 1509.0 |
| bufferStagedBytes | 43946.613 | 43946.613–43946.613 | 2128572 | 11071188.0 |
| bufferStagedGpuCopies | 5.040 | 5.040–5.040 | 8 | 1509.0 |
| bufferStagedIndexBytes | 0.000 | 0.000–0.000 | 0 | 0.0 |
| bufferFullReplacements | 13.080 | 13.080–13.080 | 19 | 3918.0 |
| bufferMidFrameWaits | 0.000 | 0.000–0.000 | 0 | 0.0 |
| renderPasses | 3.000 | 3.000–3.000 | 3 | 900.0 |
| draws | 4.000 | 4.000–4.000 | 4 | 1200.0 |
| commandBufferErrors | 0.000 | 0.000–0.000 | 0 | 0.0 |
| skippedFrames | 0.000 | 0.000–0.000 | 0 | 0.0 |

| GPU process allocation peak | Mean MiB | Run min–max MiB |
|---|---:|---:|
| sampled at each frame end | 313.1 | 313.1–313.1 |
