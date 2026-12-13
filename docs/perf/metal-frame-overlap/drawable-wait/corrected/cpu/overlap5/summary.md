| Measurement | Mean ms | Run min–max ms | One-sided 95% upper bound ms |
|---|---:|---:|---:|
| frame avg | 13.960 | 13.960–13.960 | n/a |
| frame p95 | 19.520 | 19.520–19.520 | n/a |
| frame p99 | 33.070 | 33.070–33.070 | n/a |
| steady frame avg | 13.480 | 13.480–13.480 | n/a |
| steady frame p95 | 18.790 | 18.790–18.790 | n/a |
| steady frame p99 | 20.310 | 20.310–20.310 | n/a |
| frame split INPUT | 0.002 | 0.002–0.002 | n/a |
| frame split UPDATE | 5.897 | 5.897–5.897 | n/a |
| frame split RENDER | 3.590 | 3.590–3.590 | n/a |
| frame split GPU | 3.350 | 3.350–3.350 | n/a |
| frame split Pacing | 0.000 | 0.000–0.000 | n/a |
| frame split Remainder | 1.119 | 1.119–1.119 | n/a |
| GPU frame commandBufferSpans | 3.350 | 3.350–3.350 | n/a |
| GPU frame envelope | 3.350 | 3.350–3.350 | n/a |
| input_to_present mean | 16.039 | 16.039–16.039 | n/a |
| input_to_present p99 | 25.284 | 25.284–25.284 | n/a |
| cursor_to_present mean | 7.663 | 7.663–7.663 | n/a |
| cursor_to_present p99 | 12.518 | 12.518–12.518 | n/a |
| frame_start_to_submit mean | 9.636 | 9.636–9.636 | n/a |
| frame_start_to_submit p99 | 11.587 | 11.587–11.587 | n/a |
| submit_to_present mean | 3.709 | 3.709–3.709 | n/a |
| submit_to_present p99 | 8.546 | 8.546–8.546 | n/a |
| presented_drawable_wait mean | 0.384 | 0.384–0.384 | n/a |
| presented_drawable_wait p99 | 3.426 | 3.426–3.426 | n/a |
| frame_cpu_work mean | 9.252 | 9.252–9.252 | n/a |
| frame_cpu_work p99 | 11.559 | 11.559–11.559 | n/a |

| Steady frames pooled over runs | Frames | Mean ms | p95 ms | p99 ms | Max ms |
|---|---:|---:|---:|---:|---:|
| first 75 of each run excluded | 225 | 13.484 | 18.788 | 20.309 | 22.499 |

| Fixed updates per rendered frame | Mean | Run min–max | Max in a frame |
|---|---:|---:|---:|
| update ticks | 0.80 | 0.80–0.80 | 5 |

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
