| Measurement | Mean ms | Run min–max ms | One-sided 95% upper bound ms |
|---|---:|---:|---:|
| frame avg | 18.620 | 18.620–18.620 | n/a |
| frame p95 | 26.200 | 26.200–26.200 | n/a |
| frame p99 | 31.010 | 31.010–31.010 | n/a |
| steady frame avg | 16.180 | 16.180–16.180 | n/a |
| steady frame p95 | 16.550 | 16.550–16.550 | n/a |
| steady frame p99 | 16.710 | 16.710–16.710 | n/a |
| frame split INPUT | 0.000 | 0.000–0.000 | n/a |
| frame split UPDATE | 5.064 | 5.064–5.064 | n/a |
| frame split RENDER | 5.296 | 5.296–5.296 | n/a |
| frame split GPU | 11.358 | 11.358–11.358 | n/a |
| frame split Pacing | 0.000 | 0.000–0.000 | n/a |
| frame split Remainder | -3.095 | -3.095–-3.095 | n/a |
| GPU frame commandBufferSpans | 11.358 | 11.358–11.358 | n/a |
| GPU frame envelope | 11.358 | 11.358–11.358 | n/a |
| input_to_present mean | 22.035 | 22.035–22.035 | n/a |
| input_to_present p99 | 33.124 | 33.124–33.124 | n/a |
| cursor_to_present mean | 17.017 | 17.017–17.017 | n/a |
| cursor_to_present p99 | 17.533 | 17.533–17.533 | n/a |
| frame_start_to_submit mean | 9.792 | 9.792–9.792 | n/a |
| frame_start_to_submit p99 | 10.629 | 10.629–10.629 | n/a |
| submit_to_present mean | 11.771 | 11.771–11.771 | n/a |
| submit_to_present p99 | 12.327 | 12.327–12.327 | n/a |

| Steady frames pooled over runs | Frames | Mean ms | p95 ms | p99 ms | Max ms |
|---|---:|---:|---:|---:|---:|
| first 75 of each run excluded | 225 | 16.175 | 16.553 | 16.714 | 17.032 |

| Fixed updates per rendered frame | Mean | Run min–max | Max in a frame |
|---|---:|---:|---:|
| update ticks | 1.10 | 1.10–1.10 | 8 |

| Run | Frame GPU supported | Valid / attempted | Invalid | Command buffers | Yaw deg (travel) | Overflow max entries / dropped (frames sampled) |
|---|---|---:|---:|---:|---:|---:|
| 1 | True | 300 / 300 | 0 | 300 | 0.000 (0.000) | 0 / 0 (0) |

| Run | Input latency end event | Samples / steady frames | Max frames in flight | Efficiency-core starts | Start-core histogram | Clock mapping error ms |
|---|---|---:|---:|---:|---|---:|
| run-1 | gpu-complete | 225 / 225 | 1 | 0.00% (0-3) | 4=24 5=25 6=10 7=28 8=20 9=27 10=26 11=20 12=22 13=23 | 0.0003 |

| Render device counter | Steady per frame, mean over runs | Run min–max | Max in a frame | Run total, mean |
|---|---:|---:|---:|---:|
| bufferPartialWriteAllocations | 0.000 | 0.000–0.000 | 3 | 5.0 |
| bufferPartialWriteAllocatedBytes | 0.000 | 0.000–0.000 | 41943040 | 62914560.0 |
| bufferStagedPatches | 6.093 | 6.093–6.093 | 9 | 1824.0 |
| bufferStagedBytes | 16064832.729 | 16064832.729–16064832.729 | 36140776 | 4835408140.0 |
| bufferStagedGpuCopies | 9.164 | 9.164–9.164 | 14 | 2563.0 |
| bufferStagedIndexBytes | 0.000 | 0.000–0.000 | 0 | 0.0 |
| bufferFullReplacements | 13.187 | 13.187–13.187 | 19 | 3942.0 |
| bufferMidFrameWaits | 0.000 | 0.000–0.000 | 0 | 0.0 |
| renderPasses | 3.000 | 3.000–3.000 | 3 | 900.0 |
| draws | 4.000 | 4.000–4.000 | 4 | 1200.0 |
| commandBufferErrors | 0.000 | 0.000–0.000 | 0 | 0.0 |
| skippedFrames | 0.000 | 0.000–0.000 | 0 | 0.0 |

| GPU process allocation peak | Mean MiB | Run min–max MiB |
|---|---:|---:|
| sampled at each frame end | 335.6 | 335.6–335.6 |
