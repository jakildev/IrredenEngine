| Measurement | Mean ms | Run min–max ms | One-sided 95% upper bound ms |
|---|---:|---:|---:|
| frame avg | 12.280 | 12.280–12.280 | n/a |
| frame p95 | 17.780 | 17.780–17.780 | n/a |
| frame p99 | 32.250 | 32.250–32.250 | n/a |
| steady frame avg | 11.260 | 11.260–11.260 | n/a |
| steady frame p95 | 14.230 | 14.230–14.230 | n/a |
| steady frame p99 | 15.000 | 15.000–15.000 | n/a |
| frame split INPUT | 0.001 | 0.001–0.001 | n/a |
| frame split UPDATE | 5.134 | 5.134–5.134 | n/a |
| frame split RENDER | 3.500 | 3.500–3.500 | n/a |
| frame split GPU | 2.745 | 2.745–2.745 | n/a |
| frame split Pacing | 0.000 | 0.000–0.000 | n/a |
| frame split Remainder | 0.896 | 0.896–0.896 | n/a |
| GPU frame commandBufferSpans | 2.745 | 2.745–2.745 | n/a |
| GPU frame envelope | 2.745 | 2.745–2.745 | n/a |
| input_to_present mean | 15.516 | 15.516–15.516 | n/a |
| input_to_present p99 | 21.817 | 21.817–21.817 | n/a |
| cursor_to_present mean | 6.451 | 6.451–6.451 | n/a |
| cursor_to_present p99 | 8.144 | 8.144–8.144 | n/a |
| frame_start_to_submit mean | 8.142 | 8.142–8.142 | n/a |
| frame_start_to_submit p99 | 10.748 | 10.748–10.748 | n/a |
| submit_to_present mean | 2.975 | 2.975–2.975 | n/a |
| submit_to_present p99 | 4.657 | 4.657–4.657 | n/a |

| Steady frames pooled over runs | Frames | Mean ms | p95 ms | p99 ms | Max ms |
|---|---:|---:|---:|---:|---:|
| first 75 of each run excluded | 225 | 11.256 | 14.233 | 14.999 | 16.348 |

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
