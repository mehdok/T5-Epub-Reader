# LilyGO T5 4.7-inch S3 panel driver

This directory contains the complete driver imported from the e_paper_clock project at
`60c3446c938776f78648ead376bb0a672b4e9cd4`. The import uses the clock's
ESP32-S3 Intel 8080 LCD transport and legacy RMT gate pulses. The root
[LilyGo-EPD47 license](https://github.com/Xinyuan-LilyGO/LilyGo-EPD47/blob/esp32s3/LICENSE)
is [GPL-3.0](LICENSE). LilyGO attributes the driver to [EPDiy](https://github.com/vroland/epdiy).
The local clock component has no separate license file or pinned LilyGO revision.

The CMake source list includes the four panel C files. The reader keeps the clock's
power sequence, clear cycles, grayscale contrast table and two tasks per waveform
frame. The driver now separates the writable line from the DMA buffer, waits for
the final LCD transaction, and returns allocation, LCD submission and transfer
timeout errors to its caller.
The LCD8 peripheral controls STH on GPIO40. GPIO0 drives the panel configuration
latch and cannot also be configured as a button input during panel use.
