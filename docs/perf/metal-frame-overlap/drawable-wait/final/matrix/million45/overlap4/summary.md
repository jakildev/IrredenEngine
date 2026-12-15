| Measurement | Mean ms | Run min–max ms | One-sided 95% upper bound ms |
|---|---:|---:|---:|
| frame avg | 9.730 | 9.730–9.730 | n/a |
| frame p95 | 10.070 | 10.070–10.070 | n/a |
| frame p99 | 10.540 | 10.540–10.540 | n/a |
| steady frame avg | 9.740 | 9.740–9.740 | n/a |
| steady frame p95 | 10.050 | 10.050–10.050 | n/a |
| steady frame p99 | 10.420 | 10.420–10.420 | n/a |
| frame split INPUT | 0.001 | 0.001–0.001 | n/a |
| frame split UPDATE | 0.014 | 0.014–0.014 | n/a |
| frame split RENDER | 1.234 | 1.234–1.234 | n/a |
| frame split GPU | 9.024 | 9.024–9.024 | n/a |
| frame split Pacing | 0.000 | 0.000–0.000 | n/a |
| frame split Remainder | -0.548 | -0.548–-0.548 | n/a |
| GPU frame commandBufferSpans | 9.024 | 9.024–9.024 | n/a |
| GPU frame envelope | 9.024 | 9.024–9.024 | n/a |
| input_to_present mean | 14.457 | 14.457–14.457 | n/a |
| input_to_present p99 | 21.141 | 21.141–21.141 | n/a |
| cursor_to_present mean | 10.398 | 10.398–10.398 | n/a |
| cursor_to_present p99 | 11.630 | 11.630–11.630 | n/a |
| frame_start_to_submit mean | 1.303 | 1.303–1.303 | n/a |
| frame_start_to_submit p99 | 2.012 | 2.012–2.012 | n/a |
| submit_to_present mean | 9.125 | 9.125–9.125 | n/a |
| submit_to_present p99 | 10.262 | 10.262–10.262 | n/a |

| Steady frames pooled over runs | Frames | Mean ms | p95 ms | p99 ms | Max ms |
|---|---:|---:|---:|---:|---:|
| first 75 of each run excluded | 225 | 9.736 | 10.047 | 10.423 | 10.672 |

| Fixed updates per rendered frame | Mean | Run min–max | Max in a frame |
|---|---:|---:|---:|
| update ticks | 0.60 | 0.60–0.60 | 1 |

| Run | Frame GPU supported | Valid / attempted | Invalid | Command buffers | Yaw deg (travel) | Overflow max entries / dropped (frames sampled) |
|---|---|---:|---:|---:|---:|---:|
| 1 | True | 300 / 300 | 0 | 300 | 58.310 (0.000) | 58515 / 0 (300) |

| Run | Input latency end event | Samples / steady frames | Max frames in flight | Clock mapping error ms |
|---|---|---:|---:|---:|
| run-1 | gpu-complete | 224 / 225 | 1 | 0.0002 |

| Render device counter | Steady per frame, mean over runs | Run min–max | Max in a frame | Run total, mean |
|---|---:|---:|---:|---:|
| bufferPartialWriteAllocations | 0.000 | 0.000–0.000 | 0 | 0.0 |
| bufferPartialWriteAllocatedBytes | 0.000 | 0.000–0.000 | 0 | 0.0 |
| bufferStagedPatches | 45.596 | 45.596–45.596 | 46 | 13670.0 |
| bufferStagedBytes | 1994249.707 | 1994249.707–1994249.707 | 2129116 | 591253096.0 |
| bufferFullReplacements | 32.196 | 32.196–32.196 | 35 | 9648.0 |
| bufferMidFrameWaits | 0.000 | 0.000–0.000 | 0 | 0.0 |
| renderPasses | 5.000 | 5.000–5.000 | 5 | 1500.0 |
| draws | 11.000 | 11.000–11.000 | 11 | 3300.0 |
| commandBufferErrors | 0.000 | 0.000–0.000 | 0 | 0.0 |
| skippedFrames | 0.000 | 0.000–0.000 | 0 | 0.0 |

| GPU process allocation peak | Mean MiB | Run min–max MiB |
|---|---:|---:|
| sampled at each frame end | 755.4 | 755.4–755.4 |
