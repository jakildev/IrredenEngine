| Measurement | Mean ms | Run min–max ms | One-sided 95% upper bound ms |
|---|---:|---:|---:|
| frame avg | 11.670 | 11.670–11.670 | n/a |
| frame p95 | 11.900 | 11.900–11.900 | n/a |
| frame p99 | 12.000 | 12.000–12.000 | n/a |
| steady frame avg | 11.710 | 11.710–11.710 | n/a |
| steady frame p95 | 11.900 | 11.900–11.900 | n/a |
| steady frame p99 | 12.000 | 12.000–12.000 | n/a |
| frame split INPUT | 0.000 | 0.000–0.000 | n/a |
| frame split UPDATE | 0.020 | 0.020–0.020 | n/a |
| frame split RENDER | 0.536 | 0.536–0.536 | n/a |
| frame split GPU | 11.135 | 11.135–11.135 | n/a |
| frame split Pacing | 0.000 | 0.000–0.000 | n/a |
| frame split Remainder | -0.016 | -0.016–-0.016 | n/a |
| GPU frame commandBufferSpans | 11.135 | 11.135–11.135 | n/a |
| GPU frame envelope | 11.135 | 11.135–11.135 | n/a |
| input_to_present mean | 15.288 | 15.288–15.288 | n/a |
| input_to_present p99 | 23.944 | 23.944–23.944 | n/a |
| cursor_to_present mean | 11.796 | 11.796–11.796 | n/a |
| cursor_to_present p99 | 12.393 | 12.393–12.393 | n/a |
| frame_start_to_submit mean | 0.701 | 0.701–0.701 | n/a |
| frame_start_to_submit p99 | 1.047 | 1.047–1.047 | n/a |
| submit_to_present mean | 11.235 | 11.235–11.235 | n/a |
| submit_to_present p99 | 11.874 | 11.874–11.874 | n/a |

| Steady frames pooled over runs | Frames | Mean ms | p95 ms | p99 ms | Max ms |
|---|---:|---:|---:|---:|---:|
| first 75 of each run excluded | 225 | 11.712 | 11.900 | 12.002 | 12.284 |

| Fixed updates per rendered frame | Mean | Run min–max | Max in a frame |
|---|---:|---:|---:|
| update ticks | 0.70 | 0.70–0.70 | 1 |

| Run | Frame GPU supported | Valid / attempted | Invalid | Command buffers | Yaw deg (travel) | Overflow max entries / dropped (frames sampled) |
|---|---|---:|---:|---:|---:|---:|
| 1 | True | 300 / 300 | 0 | 300 | 0.000 (0.000) | 0 / 0 (0) |

| Run | Input latency end event | Samples / steady frames | Max frames in flight | Efficiency-core starts | Start-core histogram | Clock mapping error ms |
|---|---|---:|---:|---:|---|---:|
| run-1 | gpu-complete | 225 / 225 | 1 | 0.00% (0-3) | 4=52 5=32 6=57 7=40 8=40 9=1 10=1 12=1 13=1 | 0.0001 |

| Render device counter | Steady per frame, mean over runs | Run min–max | Max in a frame | Run total, mean |
|---|---:|---:|---:|---:|
| bufferPartialWriteAllocations | 0.000 | 0.000–0.000 | 0 | 0.0 |
| bufferPartialWriteAllocatedBytes | 0.000 | 0.000–0.000 | 0 | 0.0 |
| bufferStagedPatches | 6.053 | 6.053–6.053 | 8 | 1813.0 |
| bufferStagedBytes | 831056.800 | 831056.800–831056.800 | 2128572 | 251336068.0 |
| bufferStagedGpuCopies | 6.053 | 6.053–6.053 | 8 | 1813.0 |
| bufferStagedIndexBytes | 0.000 | 0.000–0.000 | 0 | 0.0 |
| bufferFullReplacements | 14.493 | 14.493–14.493 | 19 | 4324.0 |
| bufferMidFrameWaits | 0.000 | 0.000–0.000 | 0 | 0.0 |
| renderPasses | 3.000 | 3.000–3.000 | 3 | 900.0 |
| draws | 4.000 | 4.000–4.000 | 4 | 1200.0 |
| commandBufferErrors | 0.000 | 0.000–0.000 | 0 | 0.0 |
| skippedFrames | 0.000 | 0.000–0.000 | 0 | 0.0 |

| GPU process allocation peak | Mean MiB | Run min–max MiB |
|---|---:|---:|
| sampled at each frame end | 319.6 | 319.6–319.6 |
