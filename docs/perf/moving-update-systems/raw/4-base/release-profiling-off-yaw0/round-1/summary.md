| Measurement | Mean ms | Run min–max ms | One-sided 95% upper bound ms |
|---|---:|---:|---:|
| frame avg | 13.550 | 13.550–13.550 | n/a |
| frame p95 | 13.840 | 13.840–13.840 | n/a |
| frame p99 | 13.970 | 13.970–13.970 | n/a |
| steady frame avg | 13.710 | 13.710–13.710 | n/a |
| steady frame p95 | 13.880 | 13.880–13.880 | n/a |
| steady frame p99 | 13.970 | 13.970–13.970 | n/a |
| frame split INPUT | 0.000 | 0.000–0.000 | n/a |
| frame split UPDATE | 0.012 | 0.012–0.012 | n/a |
| frame split RENDER | 0.379 | 0.379–0.379 | n/a |
| frame split GPU | 13.209 | 13.209–13.209 | n/a |
| frame split Pacing | 0.000 | 0.000–0.000 | n/a |
| frame split Remainder | -0.051 | -0.051–-0.051 | n/a |
| GPU frame commandBufferSpans | 13.209 | 13.209–13.209 | n/a |
| GPU frame envelope | 13.209 | 13.209–13.209 | n/a |
| input_to_present mean | 16.219 | 16.219–16.219 | n/a |
| input_to_present p99 | 27.603 | 27.603–27.603 | n/a |
| cursor_to_present mean | 13.777 | 13.777–13.777 | n/a |
| cursor_to_present p99 | 14.198 | 14.198–14.198 | n/a |
| frame_start_to_submit mean | 0.509 | 0.509–0.509 | n/a |
| frame_start_to_submit p99 | 0.798 | 0.798–0.798 | n/a |
| submit_to_present mean | 13.378 | 13.378–13.378 | n/a |
| submit_to_present p99 | 13.821 | 13.821–13.821 | n/a |

| Steady frames pooled over runs | Frames | Mean ms | p95 ms | p99 ms | Max ms |
|---|---:|---:|---:|---:|---:|
| first 75 of each run excluded | 225 | 13.714 | 13.879 | 13.967 | 14.796 |

| Fixed updates per rendered frame | Mean | Run min–max | Max in a frame |
|---|---:|---:|---:|
| update ticks | 0.80 | 0.80–0.80 | 1 |

| Run | Frame GPU supported | Valid / attempted | Invalid | Command buffers | Yaw deg (travel) | Overflow max entries / dropped (frames sampled) |
|---|---|---:|---:|---:|---:|---:|
| 1 | True | 300 / 300 | 0 | 300 | 0.000 (0.000) | 0 / 0 (0) |

| Run | Input latency end event | Samples / steady frames | Max frames in flight | Efficiency-core starts | Start-core histogram | Clock mapping error ms |
|---|---|---:|---:|---:|---|---:|
| run-1 | gpu-complete | 225 / 225 | 1 | 0.00% (0-3) | 9=133 10=92 | 0.0001 |

| Render device counter | Steady per frame, mean over runs | Run min–max | Max in a frame | Run total, mean |
|---|---:|---:|---:|---:|
| bufferPartialWriteAllocations | 0.000 | 0.000–0.000 | 0 | 0.0 |
| bufferPartialWriteAllocatedBytes | 0.000 | 0.000–0.000 | 0 | 0.0 |
| bufferStagedPatches | 6.129 | 6.129–6.129 | 8 | 1882.0 |
| bufferStagedBytes | 850601.244 | 850601.244–850601.244 | 2128572 | 289600816.0 |
| bufferStagedGpuCopies | 6.129 | 6.129–6.129 | 8 | 1882.0 |
| bufferStagedIndexBytes | 0.000 | 0.000–0.000 | 0 | 0.0 |
| bufferFullReplacements | 14.724 | 14.724–14.724 | 19 | 4490.0 |
| bufferMidFrameWaits | 0.000 | 0.000–0.000 | 0 | 0.0 |
| renderPasses | 3.000 | 3.000–3.000 | 3 | 900.0 |
| draws | 4.000 | 4.000–4.000 | 4 | 1200.0 |
| commandBufferErrors | 0.000 | 0.000–0.000 | 0 | 0.0 |
| skippedFrames | 0.000 | 0.000–0.000 | 0 | 0.0 |

| GPU process allocation peak | Mean MiB | Run min–max MiB |
|---|---:|---:|
| sampled at each frame end | 319.6 | 319.6–319.6 |
