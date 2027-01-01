# PSG audio compatibility

Fire Emblem routes all four legacy GBA PSG channels; previous versions ignored them. Implement square 1 (sweep), square 2, wave (two banks), and noise (LFSR) independently from Direct Sound. Mix both stereo paths on the existing PWM grid; preserve the default playback filter and the original FIFO behavior. No ROM profiles, no music assets or audio recordings, no external emulator code.

Clock the length, envelope and sweep at 256/64/128 Hz using a 512 Hz sequencer and oscillator periods derived from hardware registers. Keep time even when capture is disabled, and copy all state for deterministic snapshots. Support channel status/master disable, wave RAM bank access, stereo routing and PSG master ratio. GBA analog behavior and obscure hardware quirks remain approximations. If PSG is active, bypass the experimental Direct Sound-only adaptive filter.

Hardware reference: [GBATEK GBA sound registers](https://rust-console.github.io/gbatek-gbaonly/) and [Pan Docs audio details](https://gbdev.io/pandocs/Audio_details.html). Only hardware behavior is used.
