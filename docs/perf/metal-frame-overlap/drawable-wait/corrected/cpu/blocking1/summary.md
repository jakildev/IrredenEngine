| Measurement | Mean ms | Run min–max ms | One-sided 95% upper bound ms |
|---|---:|---:|---:|
| frame avg | 15.190 | 15.190–15.190 | n/a |
| frame p95 | 19.450 | 19.450–19.450 | n/a |
| frame p99 | 38.690 | 38.690–38.690 | n/a |
| steady frame avg | 15.010 | 15.010–15.010 | n/a |
| steady frame p95 | 19.240 | 19.240–19.240 | n/a |
| steady frame p99 | 25.690 | 25.690–25.690 | n/a |
| frame split INPUT | 0.002 | 0.002–0.002 | n/a |
| frame split UPDATE | 6.400 | 6.400–6.400 | n/a |
| frame split RENDER | 3.653 | 3.653–3.653 | n/a |
| frame split GPU | 4.104 | 4.104–4.104 | n/a |
| frame split Pacing | 0.000 | 0.000–0.000 | n/a |
| frame split Remainder | 1.036 | 1.036–1.036 | n/a |
| GPU frame commandBufferSpans | 4.104 | 4.104–4.104 | n/a |
| GPU frame envelope | 4.104 | 4.104–4.104 | n/a |
| input_to_present mean | 16.447 | 16.447–16.447 | n/a |
| input_to_present p99 | 23.940 | 23.940–23.940 | n/a |
| cursor_to_present mean | 8.550 | 8.550–8.550 | n/a |
| cursor_to_present p99 | 12.504 | 12.504–12.504 | n/a |
| frame_start_to_submit mean | 10.267 | 10.267–10.267 | n/a |
| frame_start_to_submit p99 | 18.352 | 18.352–18.352 | n/a |
| submit_to_present mean | 4.626 | 4.626–4.626 | n/a |
| submit_to_present p99 | 8.890 | 8.890–8.890 | n/a |
| presented_drawable_wait mean | 0.256 | 0.256–0.256 | n/a |
| presented_drawable_wait p99 | 2.316 | 2.316–2.316 | n/a |
| frame_cpu_work mean | 10.011 | 10.011–10.011 | n/a |
| frame_cpu_work p99 | 18.336 | 18.336–18.336 | n/a |

| Steady frames pooled over runs | Frames | Mean ms | p95 ms | p99 ms | Max ms |
|---|---:|---:|---:|---:|---:|
| first 75 of each run excluded | 225 | 15.011 | 19.239 | 25.694 | 26.331 |

| Fixed updates per rendered frame | Mean | Run min–max | Max in a frame |
|---|---:|---:|---:|
| update ticks | 0.90 | 0.90–0.90 | 6 |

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
| sampled at each frame end | 203.9 | 203.9–203.9 |
