# novenc

A lightweight, zero-overhead, one-shot PS5 payload that disables continuous background gameplay video recording (`SceAvCapture`) to prevent unnecessary internal NVMe NAND wear.

Refactored from [disco-trooper/hush](https://github.com/disco-trooper/hush) into a minimal single-shot payload following the Unix philosophy: do one thing, verify it, and exit immediately.

**Warning:** **Remote Play is NOT supported.**

## Usage

* **Run on cold boot before launching any game** (e.g., via Payload Manager or your own autoload list).
* Once all stubs are set, a notification `novenc: video capture off (4/4 slots), exiting` will pop up. After that, ring-buffer writes to the internal NAND are disabled for the current session, and you can launch your game.

## Build

Requires `clang` (14+), `lld`, and [ps5-payload-sdk](https://github.com/ps5-payload-dev/sdk).

```bash
PS5_PAYLOAD_SDK=/path/to/ps5-payload-sdk ./build.sh
```

## Credits & License

* Original method, gadget discovery, and `SceAvCapture` research by [disco-trooper](https://github.com/disco-trooper/hush).
* Licensed under **GPL-3.0** (see `LICENSE`).
