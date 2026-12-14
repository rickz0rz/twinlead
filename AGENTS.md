# Notes for coding agents

## Name and brand

- The app is "twinlead", always lowercase, also at the start of a sentence and in titles. File names, identifiers and font names (TwinleadSans, TwinleadButtons) keep their current spelling.
- The name comes from twin-lead cable: the flat, two-wire ribbon cable that connected a rooftop antenna to a TV set. Use that idea (two parallel wires, antennas, broadcast TV) for logos, icons and other assets. The current artwork is in `branding/`.
- Never use "Channels" (or Plex/Jellyfin) as part of the product name. Keep the unofficial-app and trademark notices in the README.

## Repository rules

- Never commit LAN details: addresses, host names, server names, tuner IDs, local call signs, postal codes or disk paths. Use 192.0.2.x in examples. Test fixtures must be made-up data.
- Never print or commit tokens (Plex, Jellyfin, HDHomeRun DeviceAuth). Do not log stream URLs that carry tokens.
- Never ship the Borealis (Nintendo) fonts in Linux packages.
- Write commit messages, code comments, the README and design docs in ASD-STE100 Simplified Technical English. UI strings are exempt.

Developer notes (folders, tests, `TWINLEAD_TEST_INPUT`, releases) are in `docs/development.md`.
