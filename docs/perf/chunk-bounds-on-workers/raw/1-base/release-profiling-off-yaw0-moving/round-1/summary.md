| Measurement | Mean ms | Run min–max ms | One-sided 95% upper bound ms |
|---|---:|---:|---:|
| frame avg | 18.580 | 18.580–18.580 | n/a |
| frame p95 | 25.420 | 25.420–25.420 | n/a |
| frame p99 | 34.960 | 34.960–34.960 | n/a |
| steady frame avg | 16.310 | 16.310–16.310 | n/a |
| steady frame p95 | 16.720 | 16.720–16.720 | n/a |
| steady frame p99 | 17.510 | 17.510–17.510 | n/a |
| frame split INPUT | 0.000 | 0.000–0.000 | n/a |
| frame split UPDATE | 4.164 | 4.164–4.164 | n/a |
| frame split RENDER | 6.474 | 6.474–6.474 | n/a |
| frame split GPU | 11.265 | 11.265–11.265 | n/a |
| frame split Pacing | 0.000 | 0.000–0.000 | n/a |
| frame split Remainder | -3.319 | -3.319–-3.319 | n/a |
| GPU frame commandBufferSpans | 11.265 | 11.265–11.265 | n/a |
| GPU frame envelope | 11.265 | 11.265–11.265 | n/a |
| input_to_present mean | 22.252 | 22.252–22.252 | n/a |
| input_to_present p99 | 34.350 | 34.350–34.350 | n/a |
| cursor_to_present mean | 18.211 | 18.211–18.211 | n/a |
| cursor_to_present p99 | 19.408 | 19.408–19.408 | n/a |
| frame_start_to_submit mean | 10.227 | 10.227–10.227 | n/a |
| frame_start_to_submit p99 | 11.382 | 11.382–11.382 | n/a |
| submit_to_present mean | 11.698 | 11.698–11.698 | n/a |
| submit_to_present p99 | 12.120 | 12.120–12.120 | n/a |

| Steady frames pooled over runs | Frames | Mean ms | p95 ms | p99 ms | Max ms |
|---|---:|---:|---:|---:|---:|
| first 75 of each run excluded | 225 | 16.306 | 16.719 | 17.509 | 22.465 |

| Fixed updates per rendered frame | Mean | Run min–max | Max in a frame |
|---|---:|---:|---:|
| update ticks | 1.10 | 1.10–1.10 | 8 |

| Run | Frame GPU supported | Valid / attempted | Invalid | Command buffers | Yaw deg (travel) | Overflow max entries / dropped (frames sampled) |
|---|---|---:|---:|---:|---:|---:|
| 1 | True | 300 / 300 | 0 | 300 | 0.000 (0.000) | 0 / 0 (0) |

| Run | Input latency end event | Samples / steady frames | Max frames in flight | Efficiency-core starts | Start-core histogram | Clock mapping error ms |
|---|---|---:|---:|---:|---|---:|
| run-1 | gpu-complete | 225 / 225 | 1 | 0.00% (0-3) | 4=2 5=9 6=5 7=20 8=12 9=30 10=35 11=36 12=28 13=48 | 0.0009 |

| Render device counter | Steady per frame, mean over runs | Run min–max | Max in a frame | Run total, mean |
|---|---:|---:|---:|---:|
| bufferPartialWriteAllocations | 0.000 | 0.000–0.000 | 3 | 5.0 |
| bufferPartialWriteAllocatedBytes | 0.000 | 0.000–0.000 | 41943040 | 62914560.0 |
| bufferStagedPatches | 6.044 | 6.044–6.044 | 9 | 1816.0 |
| bufferStagedBytes | 16045595.804 | 16045595.804–16045595.804 | 36140776 | 4833200820.0 |
| bufferStagedGpuCopies | 9.129 | 9.129–9.129 | 13 | 2556.0 |
| bufferStagedIndexBytes | 0.000 | 0.000–0.000 | 0 | 0.0 |
| bufferFullReplacements | 13.044 | 13.044–13.044 | 17 | 3914.0 |
| bufferMidFrameWaits | 0.000 | 0.000–0.000 | 0 | 0.0 |
| renderPasses | 3.000 | 3.000–3.000 | 3 | 900.0 |
| draws | 4.000 | 4.000–4.000 | 4 | 1200.0 |
| commandBufferErrors | 0.000 | 0.000–0.000 | 0 | 0.0 |
| skippedFrames | 0.000 | 0.000–0.000 | 0 | 0.0 |

| GPU process allocation peak | Mean MiB | Run min–max MiB |
|---|---:|---:|
| sampled at each frame end | 335.6 | 335.6–335.6 |
