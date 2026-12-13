| Measurement | Mean ms | Run min–max ms | One-sided 95% upper bound ms |
|---|---:|---:|---:|
| frame avg | 13.630 | 13.630–13.630 | n/a |
| frame p95 | 18.880 | 18.880–18.880 | n/a |
| frame p99 | 32.980 | 32.980–32.980 | n/a |
| steady frame avg | 13.430 | 13.430–13.430 | n/a |
| steady frame p95 | 18.760 | 18.760–18.760 | n/a |
| steady frame p99 | 20.270 | 20.270–20.270 | n/a |
| frame split INPUT | 0.002 | 0.002–0.002 | n/a |
| frame split UPDATE | 5.735 | 5.735–5.735 | n/a |
| frame split RENDER | 3.517 | 3.517–3.517 | n/a |
| frame split GPU | 3.201 | 3.201–3.201 | n/a |
| frame split Pacing | 0.350 | 0.350–0.350 | n/a |
| frame split Remainder | 0.830 | 0.830–0.830 | n/a |
| GPU frame commandBufferSpans | 3.201 | 3.201–3.201 | n/a |
| GPU frame envelope | 3.201 | 3.201–3.201 | n/a |
| input_to_present mean | 15.659 | 15.659–15.659 | n/a |
| input_to_present p99 | 22.355 | 22.355–22.355 | n/a |
| cursor_to_present mean | 7.270 | 7.270–7.270 | n/a |
| cursor_to_present p99 | 12.307 | 12.307–12.307 | n/a |
| frame_start_to_submit mean | 9.179 | 9.179–9.179 | n/a |
| frame_start_to_submit p99 | 11.435 | 11.435–11.435 | n/a |
| submit_to_present mean | 3.768 | 3.768–3.768 | n/a |
| submit_to_present p99 | 8.600 | 8.600–8.600 | n/a |

| Steady frames pooled over runs | Frames | Mean ms | p95 ms | p99 ms | Max ms |
|---|---:|---:|---:|---:|---:|
| first 75 of each run excluded | 225 | 13.429 | 18.760 | 20.273 | 22.246 |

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
| sampled at each frame end | 188.2 | 188.2–188.2 |
