| Measurement | Mean ms | Run min–max ms | One-sided 95% upper bound ms |
|---|---:|---:|---:|
| frame avg | 13.800 | 13.800–13.800 | n/a |
| frame p95 | 18.590 | 18.590–18.590 | n/a |
| frame p99 | 33.430 | 33.430–33.430 | n/a |
| steady frame avg | 12.470 | 12.470–12.470 | n/a |
| steady frame p95 | 14.770 | 14.770–14.770 | n/a |
| steady frame p99 | 18.740 | 18.740–18.740 | n/a |
| frame split INPUT | 0.002 | 0.002–0.002 | n/a |
| frame split UPDATE | 5.751 | 5.751–5.751 | n/a |
| frame split RENDER | 3.505 | 3.505–3.505 | n/a |
| frame split GPU | 3.198 | 3.198–3.198 | n/a |
| frame split Pacing | 0.452 | 0.452–0.452 | n/a |
| frame split Remainder | 0.896 | 0.896–0.896 | n/a |
| GPU frame commandBufferSpans | 3.198 | 3.198–3.198 | n/a |
| GPU frame envelope | 3.198 | 3.198–3.198 | n/a |
| input_to_present mean | 15.168 | 15.168–15.168 | n/a |
| input_to_present p99 | 20.736 | 20.736–20.736 | n/a |
| cursor_to_present mean | 6.645 | 6.645–6.645 | n/a |
| cursor_to_present p99 | 11.294 | 11.294–11.294 | n/a |
| frame_start_to_submit mean | 8.580 | 8.580–8.580 | n/a |
| frame_start_to_submit p99 | 10.958 | 10.958–10.958 | n/a |
| submit_to_present mean | 3.197 | 3.197–3.197 | n/a |
| submit_to_present p99 | 7.773 | 7.773–7.773 | n/a |

| Steady frames pooled over runs | Frames | Mean ms | p95 ms | p99 ms | Max ms |
|---|---:|---:|---:|---:|---:|
| first 75 of each run excluded | 225 | 12.472 | 14.765 | 18.735 | 19.669 |

| Fixed updates per rendered frame | Mean | Run min–max | Max in a frame |
|---|---:|---:|---:|
| update ticks | 0.80 | 0.80–0.80 | 6 |

| Run | Frame GPU supported | Valid / attempted | Invalid | Command buffers | Yaw deg (travel) | Overflow max entries / dropped (frames sampled) |
|---|---|---:|---:|---:|---:|---:|
| 1 | True | 300 / 300 | 0 | 300 | 0.000 (0.000) | 0 / 0 (0) |

| Run | Input latency end event | Samples / steady frames | Max frames in flight | Clock mapping error ms |
|---|---|---:|---:|---:|
| run-1 | gpu-complete | 225 / 225 | 0 | 0.0008 |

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
| sampled at each frame end | 188.2 | 188.2–188.2 |
