| Measurement | Mean ms | Run min–max ms | One-sided 95% upper bound ms |
|---|---:|---:|---:|
| frame avg | 9.670 | 9.670–9.670 | n/a |
| frame p95 | 10.060 | 10.060–10.060 | n/a |
| frame p99 | 10.500 | 10.500–10.500 | n/a |
| steady frame avg | 9.690 | 9.690–9.690 | n/a |
| steady frame p95 | 10.100 | 10.100–10.100 | n/a |
| steady frame p99 | 10.490 | 10.490–10.490 | n/a |
| frame split INPUT | 0.001 | 0.001–0.001 | n/a |
| frame split UPDATE | 0.014 | 0.014–0.014 | n/a |
| frame split RENDER | 1.274 | 1.274–1.274 | n/a |
| frame split GPU | 8.968 | 8.968–8.968 | n/a |
| frame split Pacing | 0.000 | 0.000–0.000 | n/a |
| frame split Remainder | -0.587 | -0.587–-0.587 | n/a |
| GPU frame commandBufferSpans | 8.968 | 8.968–8.968 | n/a |
| GPU frame envelope | 8.968 | 8.968–8.968 | n/a |
| input_to_present mean | 14.466 | 14.466–14.466 | n/a |
| input_to_present p99 | 20.952 | 20.952–20.952 | n/a |
| cursor_to_present mean | 10.382 | 10.382–10.382 | n/a |
| cursor_to_present p99 | 11.549 | 11.549–11.549 | n/a |
| frame_start_to_submit mean | 1.341 | 1.341–1.341 | n/a |
| frame_start_to_submit p99 | 2.028 | 2.028–2.028 | n/a |
| submit_to_present mean | 9.073 | 9.073–9.073 | n/a |
| submit_to_present p99 | 10.227 | 10.227–10.227 | n/a |

| Steady frames pooled over runs | Frames | Mean ms | p95 ms | p99 ms | Max ms |
|---|---:|---:|---:|---:|---:|
| first 75 of each run excluded | 225 | 9.693 | 10.096 | 10.495 | 10.680 |

| Fixed updates per rendered frame | Mean | Run min–max | Max in a frame |
|---|---:|---:|---:|
| update ticks | 0.60 | 0.60–0.60 | 1 |

| Run | Frame GPU supported | Valid / attempted | Invalid | Command buffers | Yaw deg (travel) | Overflow max entries / dropped (frames sampled) |
|---|---|---:|---:|---:|---:|---:|
| 1 | True | 300 / 300 | 0 | 300 | 58.310 (0.000) | 58515 / 0 (301) |

| Run | Input latency end event | Samples / steady frames | Max frames in flight | Clock mapping error ms |
|---|---|---:|---:|---:|
| run-1 | gpu-complete | 224 / 225 | 1 | 0.0002 |

| Render device counter | Steady per frame, mean over runs | Run min–max | Max in a frame | Run total, mean |
|---|---:|---:|---:|---:|
| bufferPartialWriteAllocations | 0.000 | 0.000–0.000 | 0 | 0.0 |
| bufferPartialWriteAllocatedBytes | 0.000 | 0.000–0.000 | 0 | 0.0 |
| bufferStagedPatches | 45.591 | 45.591–45.591 | 46 | 13687.0 |
| bufferStagedBytes | 1948271.093 | 1948271.093–1948271.093 | 2129116 | 589452860.0 |
| bufferFullReplacements | 32.280 | 32.280–32.280 | 35 | 9690.0 |
| bufferMidFrameWaits | 0.000 | 0.000–0.000 | 0 | 0.0 |
| renderPasses | 5.000 | 5.000–5.000 | 5 | 1500.0 |
| draws | 11.000 | 11.000–11.000 | 11 | 3300.0 |
| commandBufferErrors | 0.000 | 0.000–0.000 | 0 | 0.0 |
| skippedFrames | 0.000 | 0.000–0.000 | 0 | 0.0 |

| GPU process allocation peak | Mean MiB | Run min–max MiB |
|---|---:|---:|
| sampled at each frame end | 755.4 | 755.4–755.4 |
