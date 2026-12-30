| Measurement | Mean ms | Run min–max ms | One-sided 95% upper bound ms |
|---|---:|---:|---:|
| frame avg | 11.450 | 11.450–11.450 | n/a |
| frame p95 | 11.560 | 11.560–11.560 | n/a |
| frame p99 | 11.590 | 11.590–11.590 | n/a |
| steady frame avg | 11.490 | 11.490–11.490 | n/a |
| steady frame p95 | 11.550 | 11.550–11.550 | n/a |
| steady frame p99 | 11.590 | 11.590–11.590 | n/a |
| frame split INPUT | 0.000 | 0.000–0.000 | n/a |
| frame split UPDATE | 0.010 | 0.010–0.010 | n/a |
| frame split RENDER | 0.376 | 0.376–0.376 | n/a |
| frame split GPU | 11.069 | 11.069–11.069 | n/a |
| frame split Pacing | 0.000 | 0.000–0.000 | n/a |
| frame split Remainder | -0.003 | -0.003–-0.003 | n/a |
| GPU frame commandBufferSpans | 11.069 | 11.069–11.069 | n/a |
| GPU frame envelope | 11.069 | 11.069–11.069 | n/a |
| input_to_present mean | 15.101 | 15.101–15.101 | n/a |
| input_to_present p99 | 23.231 | 23.231–23.231 | n/a |
| cursor_to_present mean | 11.520 | 11.520–11.520 | n/a |
| cursor_to_present p99 | 11.834 | 11.834–11.834 | n/a |
| frame_start_to_submit mean | 0.443 | 0.443–0.443 | n/a |
| frame_start_to_submit p99 | 0.552 | 0.552–0.552 | n/a |
| submit_to_present mean | 11.136 | 11.136–11.136 | n/a |
| submit_to_present p99 | 11.446 | 11.446–11.446 | n/a |

| Steady frames pooled over runs | Frames | Mean ms | p95 ms | p99 ms | Max ms |
|---|---:|---:|---:|---:|---:|
| first 75 of each run excluded | 225 | 11.489 | 11.552 | 11.586 | 11.957 |

| Fixed updates per rendered frame | Mean | Run min–max | Max in a frame |
|---|---:|---:|---:|
| update ticks | 0.70 | 0.70–0.70 | 1 |

| Run | Frame GPU supported | Valid / attempted | Invalid | Command buffers | Yaw deg (travel) | Overflow max entries / dropped (frames sampled) |
|---|---|---:|---:|---:|---:|---:|
| 1 | True | 300 / 300 | 0 | 300 | 0.000 (0.000) | 0 / 0 (0) |

| Run | Input latency end event | Samples / steady frames | Max frames in flight | Efficiency-core starts | Start-core histogram | Clock mapping error ms |
|---|---|---:|---:|---:|---|---:|
| run-1 | gpu-complete | 225 / 225 | 1 | 0.00% (0-3) | 9=123 10=102 | 0.0001 |

| Render device counter | Steady per frame, mean over runs | Run min–max | Max in a frame | Run total, mean |
|---|---:|---:|---:|---:|
| bufferPartialWriteAllocations | 0.000 | 0.000–0.000 | 0 | 0.0 |
| bufferPartialWriteAllocatedBytes | 0.000 | 0.000–0.000 | 0 | 0.0 |
| bufferStagedPatches | 6.009 | 6.009–6.009 | 8 | 1803.0 |
| bufferStagedBytes | 756907.573 | 756907.573–756907.573 | 2128572 | 226388844.0 |
| bufferStagedGpuCopies | 6.009 | 6.009–6.009 | 8 | 1803.0 |
| bufferStagedIndexBytes | 0.000 | 0.000–0.000 | 0 | 0.0 |
| bufferFullReplacements | 14.382 | 14.382–14.382 | 19 | 4313.0 |
| bufferMidFrameWaits | 0.000 | 0.000–0.000 | 0 | 0.0 |
| renderPasses | 3.000 | 3.000–3.000 | 3 | 900.0 |
| draws | 4.000 | 4.000–4.000 | 4 | 1200.0 |
| commandBufferErrors | 0.000 | 0.000–0.000 | 0 | 0.0 |
| skippedFrames | 0.000 | 0.000–0.000 | 0 | 0.0 |

| GPU process allocation peak | Mean MiB | Run min–max MiB |
|---|---:|---:|
| sampled at each frame end | 319.6 | 319.6–319.6 |
