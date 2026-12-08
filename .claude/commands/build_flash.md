# Build and Flash Hactar Firmware

This skill has been split into three focused skills. Run them in order:

1. `/setup_env` — Check and configure the development environment (ESP-IDF, Rust, shell config, submodules)
2. `/build` — Activate ESP-IDF and build all firmware targets
3. `/flash` — Flash chips and configure the device

Use the individual skills when you only need part of the workflow (e.g. `/build` after
environment is already set up, or `/flash` to reflash without rebuilding).
