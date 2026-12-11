| Measurement | Mean ms | Run min–max ms | One-sided 95% upper bound ms |
|---|---:|---:|---:|
| frame avg | 22.660 | 22.660–22.660 | n/a |
| frame p95 | 27.170 | 27.170–27.170 | n/a |
| frame p99 | 39.400 | 39.400–39.400 | n/a |
| steady frame avg | 20.740 | 20.740–20.740 | n/a |
| steady frame p95 | 27.050 | 27.050–27.050 | n/a |
| steady frame p99 | 30.130 | 30.130–30.130 | n/a |
| frame split INPUT | 0.003 | 0.003–0.003 | n/a |
| frame split UPDATE | 6.586 | 6.586–6.586 | n/a |
| frame split RENDER | 5.241 | 5.241–5.241 | n/a |
| frame split GPU | 11.216 | 11.216–11.216 | n/a |
| frame split Pacing | 0.000 | 0.000–0.000 | n/a |
| frame split Remainder | -0.382 | -0.382–-0.382 | n/a |
| GPU frame commandBufferSpans | 11.216 | 11.216–11.216 | n/a |
| GPU frame envelope | 11.216 | 11.216–11.216 | n/a |
| input_to_present mean | 21.834 | 21.834–21.834 | n/a |
| input_to_present p99 | 24.999 | 24.999–24.999 | n/a |
| cursor_to_present mean | 16.823 | 16.823–16.823 | n/a |
| cursor_to_present p99 | 17.473 | 17.473–17.473 | n/a |
| frame_start_to_submit mean | 11.409 | 11.409–11.409 | n/a |
| frame_start_to_submit p99 | 18.509 | 18.509–18.509 | n/a |
| submit_to_present mean | 11.652 | 11.652–11.652 | n/a |
| submit_to_present p99 | 12.196 | 12.196–12.196 | n/a |

| Steady frames pooled over runs | Frames | Mean ms | p95 ms | p99 ms | Max ms |
|---|---:|---:|---:|---:|---:|
| first 75 of each run excluded | 225 | 20.743 | 27.054 | 30.129 | 39.397 |

| Fixed updates per rendered frame | Mean | Run min–max | Max in a frame |
|---|---:|---:|---:|
| update ticks | 1.30 | 1.30–1.30 | 8 |

| Run | Frame GPU supported | Valid / attempted | Invalid | Command buffers | Yaw deg (travel) | Overflow max entries / dropped (frames sampled) |
|---|---|---:|---:|---:|---:|---:|
| 1 | True | 300 / 300 | 0 | 300 | 0.000 (0.000) | 0 / 0 (0) |

| Run | Input latency end event | Samples / steady frames | Max frames in flight | Clock mapping error ms |
|---|---|---:|---:|---:|
| run-1 | gpu-complete | 225 / 225 | 1 | 0.0006 |

| Render device counter | Steady per frame, mean over runs | Run min–max | Max in a frame | Run total, mean |
|---|---:|---:|---:|---:|
| bufferPartialWriteAllocations | 0.000 | 0.000–0.000 | 3 | 5.0 |
| bufferPartialWriteAllocatedBytes | 0.000 | 0.000–0.000 | 41943040 | 62914560.0 |
| bufferStagedPatches | 6.027 | 6.027–6.027 | 9 | 1809.0 |
| bufferStagedBytes | 16015187.520 | 16015187.520–16015187.520 | 36140776 | 4824188816.0 |
| bufferFullReplacements | 13.053 | 13.053–13.053 | 19 | 3912.0 |
| bufferMidFrameWaits | 0.000 | 0.000–0.000 | 0 | 0.0 |
| renderPasses | 3.000 | 3.000–3.000 | 3 | 900.0 |
| draws | 4.000 | 4.000–4.000 | 4 | 1200.0 |
| commandBufferErrors | 0.000 | 0.000–0.000 | 0 | 0.0 |
| skippedFrames | 0.000 | 0.000–0.000 | 0 | 0.0 |

| GPU process allocation peak | Mean MiB | Run min–max MiB |
|---|---:|---:|
| sampled at each frame end | 334.1 | 334.1–334.1 |
