| Measurement | Mean ms | Run min–max ms | One-sided 95% upper bound ms |
|---|---:|---:|---:|
| frame avg | 11.890 | 11.890–11.890 | n/a |
| frame p95 | 12.220 | 12.220–12.220 | n/a |
| frame p99 | 12.570 | 12.570–12.570 | n/a |
| steady frame avg | 11.890 | 11.890–11.890 | n/a |
| steady frame p95 | 12.190 | 12.190–12.190 | n/a |
| steady frame p99 | 12.570 | 12.570–12.570 | n/a |
| frame split INPUT | 0.002 | 0.002–0.002 | n/a |
| frame split UPDATE | 0.018 | 0.018–0.018 | n/a |
| frame split RENDER | 0.465 | 0.465–0.465 | n/a |
| frame split GPU | 11.150 | 11.150–11.150 | n/a |
| frame split Pacing | 0.000 | 0.000–0.000 | n/a |
| frame split Remainder | 0.257 | 0.257–0.257 | n/a |
| GPU frame commandBufferSpans | 11.150 | 11.150–11.150 | n/a |
| GPU frame envelope | 11.150 | 11.150–11.150 | n/a |
| input_to_present mean | 15.147 | 15.147–15.147 | n/a |
| input_to_present p99 | 24.059 | 24.059–24.059 | n/a |
| cursor_to_present mean | 11.717 | 11.717–11.717 | n/a |
| cursor_to_present p99 | 12.147 | 12.147–12.147 | n/a |
| frame_start_to_submit mean | 0.543 | 0.543–0.543 | n/a |
| frame_start_to_submit p99 | 1.026 | 1.026–1.026 | n/a |
| submit_to_present mean | 11.225 | 11.225–11.225 | n/a |
| submit_to_present p99 | 11.556 | 11.556–11.556 | n/a |
| presented_drawable_wait mean | 0.015 | 0.015–0.015 | n/a |
| presented_drawable_wait p99 | 0.032 | 0.032–0.032 | n/a |
| frame_cpu_work mean | 0.528 | 0.528–0.528 | n/a |
| frame_cpu_work p99 | 1.002 | 1.002–1.002 | n/a |

| Steady frames pooled over runs | Frames | Mean ms | p95 ms | p99 ms | Max ms |
|---|---:|---:|---:|---:|---:|
| first 75 of each run excluded | 225 | 11.888 | 12.188 | 12.568 | 12.757 |

| Fixed updates per rendered frame | Mean | Run min–max | Max in a frame |
|---|---:|---:|---:|
| update ticks | 0.70 | 0.70–0.70 | 1 |

| Run | Frame GPU supported | Valid / attempted | Invalid | Command buffers | Yaw deg (travel) | Overflow max entries / dropped (frames sampled) |
|---|---|---:|---:|---:|---:|---:|
| 1 | True | 300 / 300 | 0 | 300 | 0.000 (0.000) | 0 / 0 (0) |

| Run | Input latency end event | Samples / steady frames | Max frames in flight | Clock mapping error ms |
|---|---|---:|---:|---:|
| run-1 | gpu-complete | 224 / 225 | 0 | 0.0005 |

| Render device counter | Steady per frame, mean over runs | Run min–max | Max in a frame | Run total, mean |
|---|---:|---:|---:|---:|
| bufferPartialWriteAllocations | 0.000 | 0.000–0.000 | 0 | 0.0 |
| bufferPartialWriteAllocatedBytes | 0.000 | 0.000–0.000 | 0 | 0.0 |
| bufferStagedPatches | 5.000 | 5.000–5.000 | 5 | 1500.0 |
| bufferStagedBytes | 15776.000 | 15776.000–15776.000 | 15776 | 4732800.0 |
| bufferFullReplacements | 13.000 | 13.000–13.000 | 13 | 3900.0 |
| bufferMidFrameWaits | 0.000 | 0.000–0.000 | 0 | 0.0 |
| renderPasses | 3.000 | 3.000–3.000 | 3 | 900.0 |
| draws | 4.000 | 4.000–4.000 | 4 | 1200.0 |
| commandBufferErrors | 0.000 | 0.000–0.000 | 0 | 0.0 |
| skippedFrames | 0.000 | 0.000–0.000 | 0 | 0.0 |

| GPU process allocation peak | Mean MiB | Run min–max MiB |
|---|---:|---:|
| sampled at each frame end | 347.6 | 347.6–347.6 |
