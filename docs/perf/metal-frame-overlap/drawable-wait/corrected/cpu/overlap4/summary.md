| Measurement | Mean ms | Run min–max ms | One-sided 95% upper bound ms |
|---|---:|---:|---:|
| frame avg | 14.840 | 14.840–14.840 | n/a |
| frame p95 | 19.420 | 19.420–19.420 | n/a |
| frame p99 | 32.270 | 32.270–32.270 | n/a |
| steady frame avg | 13.780 | 13.780–13.780 | n/a |
| steady frame p95 | 18.910 | 18.910–18.910 | n/a |
| steady frame p99 | 19.830 | 19.830–19.830 | n/a |
| frame split INPUT | 0.002 | 0.002–0.002 | n/a |
| frame split UPDATE | 6.277 | 6.277–6.277 | n/a |
| frame split RENDER | 3.641 | 3.641–3.641 | n/a |
| frame split GPU | 3.812 | 3.812–3.812 | n/a |
| frame split Pacing | 0.000 | 0.000–0.000 | n/a |
| frame split Remainder | 1.111 | 1.111–1.111 | n/a |
| GPU frame commandBufferSpans | 3.812 | 3.812–3.812 | n/a |
| GPU frame envelope | 3.812 | 3.812–3.812 | n/a |
| input_to_present mean | 15.951 | 15.951–15.951 | n/a |
| input_to_present p99 | 23.868 | 23.868–23.868 | n/a |
| cursor_to_present mean | 7.839 | 7.839–7.839 | n/a |
| cursor_to_present p99 | 12.706 | 12.706–12.706 | n/a |
| frame_start_to_submit mean | 9.832 | 9.832–9.832 | n/a |
| frame_start_to_submit p99 | 11.503 | 11.503–11.503 | n/a |
| submit_to_present mean | 3.815 | 3.815–3.815 | n/a |
| submit_to_present p99 | 9.045 | 9.045–9.045 | n/a |
| presented_drawable_wait mean | 0.423 | 0.423–0.423 | n/a |
| presented_drawable_wait p99 | 3.435 | 3.435–3.435 | n/a |
| frame_cpu_work mean | 9.408 | 9.408–9.408 | n/a |
| frame_cpu_work p99 | 11.474 | 11.474–11.474 | n/a |

| Steady frames pooled over runs | Frames | Mean ms | p95 ms | p99 ms | Max ms |
|---|---:|---:|---:|---:|---:|
| first 75 of each run excluded | 225 | 13.783 | 18.912 | 19.825 | 20.124 |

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
| sampled at each frame end | 199.9 | 199.9–199.9 |
