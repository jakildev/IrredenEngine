| Measurement | Mean ms | Run min–max ms | One-sided 95% upper bound ms |
|---|---:|---:|---:|
| frame avg | 11.780 | 11.780–11.780 | n/a |
| frame p95 | 12.020 | 12.020–12.020 | n/a |
| frame p99 | 12.140 | 12.140–12.140 | n/a |
| steady frame avg | 11.770 | 11.770–11.770 | n/a |
| steady frame p95 | 12.020 | 12.020–12.020 | n/a |
| steady frame p99 | 12.140 | 12.140–12.140 | n/a |
| frame split INPUT | 0.001 | 0.001–0.001 | n/a |
| frame split UPDATE | 0.015 | 0.015–0.015 | n/a |
| frame split RENDER | 0.416 | 0.416–0.416 | n/a |
| frame split GPU | 11.132 | 11.132–11.132 | n/a |
| frame split Pacing | 0.000 | 0.000–0.000 | n/a |
| frame split Remainder | 0.212 | 0.212–0.212 | n/a |
| GPU frame commandBufferSpans | 11.132 | 11.132–11.132 | n/a |
| GPU frame envelope | 11.132 | 11.132–11.132 | n/a |
| input_to_present mean | 15.125 | 15.125–15.125 | n/a |
| input_to_present p99 | 23.730 | 23.730–23.730 | n/a |
| cursor_to_present mean | 11.635 | 11.635–11.635 | n/a |
| cursor_to_present p99 | 11.961 | 11.961–11.961 | n/a |
| frame_start_to_submit mean | 0.478 | 0.478–0.478 | n/a |
| frame_start_to_submit p99 | 0.651 | 0.651–0.651 | n/a |
| submit_to_present mean | 11.197 | 11.197–11.197 | n/a |
| submit_to_present p99 | 11.484 | 11.484–11.484 | n/a |
| presented_drawable_wait mean | 0.011 | 0.011–0.011 | n/a |
| presented_drawable_wait p99 | 0.020 | 0.020–0.020 | n/a |
| frame_cpu_work mean | 0.467 | 0.467–0.467 | n/a |
| frame_cpu_work p99 | 0.631 | 0.631–0.631 | n/a |

| Steady frames pooled over runs | Frames | Mean ms | p95 ms | p99 ms | Max ms |
|---|---:|---:|---:|---:|---:|
| first 75 of each run excluded | 225 | 11.772 | 12.023 | 12.144 | 12.318 |

| Fixed updates per rendered frame | Mean | Run min–max | Max in a frame |
|---|---:|---:|---:|
| update ticks | 0.70 | 0.70–0.70 | 1 |

| Run | Frame GPU supported | Valid / attempted | Invalid | Command buffers | Yaw deg (travel) | Overflow max entries / dropped (frames sampled) |
|---|---|---:|---:|---:|---:|---:|
| 1 | True | 300 / 300 | 0 | 300 | 0.000 (0.000) | 0 / 0 (0) |

| Run | Input latency end event | Samples / steady frames | Max frames in flight | Clock mapping error ms |
|---|---|---:|---:|---:|
| run-1 | gpu-complete | 224 / 225 | 0 | 0.0003 |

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
