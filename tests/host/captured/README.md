# tests/host/captured

The captured descriptor sets that come in (roadmap question 356; design record 0017, section 5.1): `sbx4`, `alc4080`, `play2`, `umtab`, `brio100` and `cx31993m`, each a device's own descriptors as a request read them, from usb-wdm-free at commit `8f8ad83c33aa0f3f916b4b37bfa3caf1bdbee30b`. Each `<set>-<part>.hex` is one binary file there, as lower-case hex bytes, 16 to a line (a tracked file is ASCII text here); `scripts/arrival-audio/captured-sets.json` names its blob, size and SHA-256, and `scripts/arrival-audio/audio_arrival.py check` turns each back into bytes and compares it with the blob.

| Set | Device | Parts |
|---|---|---|
| `sbx4` | Creative Sound Blaster X4, 041E:3278 | `config0` (1,143 bytes), `xpconf` (1,044, the function's configuration as Windows XP's composite parent gives it), `device`, `qualifier` |
| `alc4080` | Realtek ALC4080 on a board, 0B05:1B9B | `config0` (3,619), `device` |
| `play2` | Creative Sound Blaster Play! 2, 041E:323D | `config0` (273), `device`, `hidreport` |
| `umtab` | Roland UM-ONE mk2, 0582:0168 (TAB) | `config0` (101), `device` |
| `cx31993m` | CX31993 with MAX97220 dongle, 3302:12C3 | `config0` (285), `device` |
| `brio100` | Logitech Brio 100, 046D:094C | `config0` (2,453), `device` |

The bytes hold no serial number: a string is an index in a descriptor, and no string's text is here. `cx31993m` came in by a later answer, for host vectors only: the real device is never passed through or sent a request (record 0017, section 5.1, rule 1). The other three sets of the record, `sbx1`, `logi0a64` and `umone2`, are left to a later choice. `umtab` is for the MIDI core's tests (task 7.9), read by `tests/host/rdcumdtu.c` (record 0020, section 5.1); of the audio core's, `rdcuauvt.c` reads it only to see that it holds no audio function.
