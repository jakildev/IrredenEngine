| Measurement | Mean ms | Run min–max ms | One-sided 95% upper bound ms |
|---|---:|---:|---:|
| frame avg | 34.120 | 34.120–34.120 | n/a |
| frame p95 | 69.220 | 69.220–69.220 | n/a |
| frame p99 | 82.710 | 82.710–82.710 | n/a |
| steady frame avg | 35.480 | 35.480–35.480 | n/a |
| steady frame p95 | 70.390 | 70.390–70.390 | n/a |
| steady frame p99 | 81.310 | 81.310–81.310 | n/a |
| frame split INPUT | 0.000 | 0.000–0.000 | n/a |
| frame split UPDATE | 13.952 | 13.952–13.952 | n/a |
| frame split RENDER | 6.178 | 6.178–6.178 | n/a |
| frame split GPU | 12.461 | 12.461–12.461 | n/a |
| frame split Pacing | 0.000 | 0.000–0.000 | n/a |
| frame split Remainder | 1.525 | 1.525–1.525 | n/a |
| GPU frame commandBufferSpans | 12.461 | 12.461–12.461 | n/a |
| GPU frame envelope | 12.461 | 12.461–12.461 | n/a |
| input_to_present mean | 26.282 | 26.282–26.282 | n/a |
| input_to_present p99 | 44.060 | 44.060–44.060 | n/a |
| cursor_to_present mean | 19.760 | 19.760–19.760 | n/a |
| cursor_to_present p99 | 27.688 | 27.688–27.688 | n/a |
| frame_start_to_submit mean | 21.987 | 21.987–21.987 | n/a |
| frame_start_to_submit p99 | 66.302 | 66.302–66.302 | n/a |
| submit_to_present mean | 13.335 | 13.335–13.335 | n/a |
| submit_to_present p99 | 17.282 | 17.282–17.282 | n/a |

| Steady frames pooled over runs | Frames | Mean ms | p95 ms | p99 ms | Max ms |
|---|---:|---:|---:|---:|---:|
| first 75 of each run excluded | 225 | 35.483 | 70.387 | 81.311 | 83.376 |

| Fixed updates per rendered frame | Mean | Run min–max | Max in a frame |
|---|---:|---:|---:|
| update ticks | 2.00 | 2.00–2.00 | 8 |

| Run | Frame GPU supported | Valid / attempted | Invalid | Command buffers | Yaw deg (travel) | Overflow max entries / dropped (frames sampled) |
|---|---|---:|---:|---:|---:|---:|
| 1 | True | 300 / 300 | 0 | 300 | 0.000 (0.000) | 0 / 0 (0) |

| Run | Input latency end event | Samples / steady frames | Max frames in flight | Efficiency-core starts | Start-core histogram | Clock mapping error ms |
|---|---|---:|---:|---:|---|---:|
| run-1 | gpu-complete | 225 / 225 | 0 | 0.00% (0-3) | 4=65 5=31 6=26 7=28 8=9 9=13 10=7 11=19 12=14 13=13 | 0.0027 |

| Render device counter | Steady per frame, mean over runs | Run min–max | Max in a frame | Run total, mean |
|---|---:|---:|---:|---:|
| bufferPartialWriteAllocations | 0.000 | 0.000–0.000 | 3 | 5.0 |
| bufferPartialWriteAllocatedBytes | 0.000 | 0.000–0.000 | 41943040 | 62914560.0 |
| bufferStagedPatches | 6.000 | 6.000–6.000 | 9 | 1803.0 |
| bufferStagedBytes | 15998828.800 | 15998828.800–15998828.800 | 36140776 | 4820401608.0 |
| bufferStagedGpuCopies | 8.964 | 8.964–8.964 | 13 | 2541.0 |
| bufferStagedIndexBytes | 0.000 | 0.000–0.000 | 0 | 0.0 |
| bufferFullReplacements | 13.000 | 13.000–13.000 | 13 | 3900.0 |
| bufferMidFrameWaits | 0.000 | 0.000–0.000 | 0 | 0.0 |
| renderPasses | 3.000 | 3.000–3.000 | 3 | 900.0 |
| draws | 4.000 | 4.000–4.000 | 4 | 1200.0 |
| commandBufferErrors | 0.000 | 0.000–0.000 | 0 | 0.0 |
| skippedFrames | 0.000 | 0.000–0.000 | 0 | 0.0 |

| GPU process allocation peak | Mean MiB | Run min–max MiB |
|---|---:|---:|
| sampled at each frame end | 335.6 | 335.6–335.6 |
