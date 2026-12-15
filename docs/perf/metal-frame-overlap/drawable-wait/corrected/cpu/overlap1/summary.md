| Measurement | Mean ms | Run min–max ms | One-sided 95% upper bound ms |
|---|---:|---:|---:|
| frame avg | 13.750 | 13.750–13.750 | n/a |
| frame p95 | 18.480 | 18.480–18.480 | n/a |
| frame p99 | 36.440 | 36.440–36.440 | n/a |
| steady frame avg | 12.790 | 12.790–12.790 | n/a |
| steady frame p95 | 15.320 | 15.320–15.320 | n/a |
| steady frame p99 | 18.370 | 18.370–18.370 | n/a |
| frame split INPUT | 0.002 | 0.002–0.002 | n/a |
| frame split UPDATE | 5.852 | 5.852–5.852 | n/a |
| frame split RENDER | 3.576 | 3.576–3.576 | n/a |
| frame split GPU | 3.119 | 3.119–3.119 | n/a |
| frame split Pacing | 0.000 | 0.000–0.000 | n/a |
| frame split Remainder | 1.201 | 1.201–1.201 | n/a |
| GPU frame commandBufferSpans | 3.119 | 3.119–3.119 | n/a |
| GPU frame envelope | 3.119 | 3.119–3.119 | n/a |
| input_to_present mean | 15.844 | 15.844–15.844 | n/a |
| input_to_present p99 | 24.722 | 24.722–24.722 | n/a |
| cursor_to_present mean | 7.277 | 7.277–7.277 | n/a |
| cursor_to_present p99 | 11.766 | 11.766–11.766 | n/a |
| frame_start_to_submit mean | 9.448 | 9.448–9.448 | n/a |
| frame_start_to_submit p99 | 11.004 | 11.004–11.004 | n/a |
| submit_to_present mean | 3.203 | 3.203–3.203 | n/a |
| submit_to_present p99 | 7.783 | 7.783–7.783 | n/a |
| presented_drawable_wait mean | 0.547 | 0.547–0.547 | n/a |
| presented_drawable_wait p99 | 3.445 | 3.445–3.445 | n/a |
| frame_cpu_work mean | 8.901 | 8.901–8.901 | n/a |
| frame_cpu_work p99 | 10.990 | 10.990–10.990 | n/a |

| Steady frames pooled over runs | Frames | Mean ms | p95 ms | p99 ms | Max ms |
|---|---:|---:|---:|---:|---:|
| first 75 of each run excluded | 225 | 12.790 | 15.321 | 18.366 | 18.898 |

| Fixed updates per rendered frame | Mean | Run min–max | Max in a frame |
|---|---:|---:|---:|
| update ticks | 0.80 | 0.80–0.80 | 5 |

| Run | Frame GPU supported | Valid / attempted | Invalid | Command buffers | Yaw deg (travel) | Overflow max entries / dropped (frames sampled) |
|---|---|---:|---:|---:|---:|---:|
| 1 | True | 300 / 300 | 0 | 300 | 0.000 (0.000) | 0 / 0 (0) |

| Run | Input latency end event | Samples / steady frames | Max frames in flight | Clock mapping error ms |
|---|---|---:|---:|---:|
| run-1 | gpu-complete | 225 / 225 | 0 | 0.0006 |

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
