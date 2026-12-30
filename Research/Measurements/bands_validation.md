# Free bands: the sound against independent formulas

900 random settings of 1 to 6 bands (bells 12-36 dB/oct, shelves and cuts 6-48 dB/oct), impulse response of the audio path, zero latency.
Distance (dB) from the analog response computed in Python from the definitions, where that response is above -24 dB.
The largest ones are cuts set close to half the sample rate (a low cut at 15 kHz and above).

| Sample rate | Range | Points | Median | 95 % | 99 % | Worst |
|---|---|---|---|---|---|---|
| 44100 | up to 5 kHz | 26571 | 0.0001 | 0.043 | 0.147 | 1.11 |
| 44100 | 5 to 10 kHz | 3150 | 0.0075 | 0.223 | 0.530 | 1.83 |
| 44100 | 10 to 16 kHz | 2066 | 0.0064 | 0.251 | 0.913 | 3.28 |
| 44100 | 16 to 20 kHz | 1026 | 0.0050 | 0.314 | 0.872 | 1.53 |
| 48000 | up to 5 kHz | 26951 | 0.0001 | 0.038 | 0.110 | 0.54 |
| 48000 | 5 to 10 kHz | 3035 | 0.0062 | 0.197 | 0.409 | 0.88 |
| 48000 | 10 to 16 kHz | 2182 | 0.0065 | 0.375 | 0.756 | 2.27 |
| 48000 | 16 to 20 kHz | 1061 | 0.0050 | 0.391 | 0.946 | 1.05 |
| 96000 | up to 5 kHz | 23645 | 0.0000 | 0.014 | 0.064 | 0.24 |
| 96000 | 5 to 10 kHz | 2908 | 0.0022 | 0.099 | 0.271 | 0.62 |
| 96000 | 10 to 16 kHz | 1862 | 0.0028 | 0.081 | 0.264 | 0.64 |
| 96000 | 16 to 20 kHz | 813 | 0.0021 | 0.081 | 0.288 | 0.54 |
