| Measurement | Mean ms | Run min–max ms | One-sided 95% upper bound ms |
|---|---:|---:|---:|
| frame avg | 12.110 | 12.110–12.110 | n/a |
| frame p95 | 15.080 | 15.080–15.080 | n/a |
| frame p99 | 32.420 | 32.420–32.420 | n/a |
| steady frame avg | 11.540 | 11.540–11.540 | n/a |
| steady frame p95 | 14.690 | 14.690–14.690 | n/a |
| steady frame p99 | 17.780 | 17.780–17.780 | n/a |
| frame split INPUT | 0.001 | 0.001–0.001 | n/a |
| frame split UPDATE | 5.145 | 5.145–5.145 | n/a |
| frame split RENDER | 3.512 | 3.512–3.512 | n/a |
| frame split GPU | 2.656 | 2.656–2.656 | n/a |
| frame split Pacing | 0.000 | 0.000–0.000 | n/a |
| frame split Remainder | 0.800 | 0.800–0.800 | n/a |
| GPU frame commandBufferSpans | 2.656 | 2.656–2.656 | n/a |
| GPU frame envelope | 2.656 | 2.656–2.656 | n/a |
| input_to_present mean | 15.588 | 15.588–15.588 | n/a |
| input_to_present p99 | 22.076 | 22.076–22.076 | n/a |
| cursor_to_present mean | 6.495 | 6.495–6.495 | n/a |
| cursor_to_present p99 | 10.650 | 10.650–10.650 | n/a |
| frame_start_to_submit mean | 8.412 | 8.412–8.412 | n/a |
| frame_start_to_submit p99 | 11.141 | 11.141–11.141 | n/a |
| submit_to_present mean | 2.993 | 2.993–2.993 | n/a |
| submit_to_present p99 | 7.207 | 7.207–7.207 | n/a |

| Steady frames pooled over runs | Frames | Mean ms | p95 ms | p99 ms | Max ms |
|---|---:|---:|---:|---:|---:|
| first 75 of each run excluded | 225 | 11.544 | 14.685 | 17.785 | 20.466 |

| Fixed updates per rendered frame | Mean | Run min–max | Max in a frame |
|---|---:|---:|---:|
| update ticks | 0.70 | 0.70–0.70 | 6 |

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
| sampled at each frame end | 213.9 | 213.9–213.9 |
