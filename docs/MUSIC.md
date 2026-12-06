# Music

Background music is generated with **Suno (Pro plan, commercial use permitted)**.
Sound effects (`punch`, `kick`, `bell`, crowd, UI, ...) are synthesised by
[`tools/gen_sounds.py`](../tools/gen_sounds.py) and are fully original.

Drop the exported tracks into `assets/sounds/` with the file names below.
`.mp3`, `.ogg` and `.wav` all work; the game loops each track automatically.
If a track is missing, the game falls back to the synthesised `menu_music.wav` / crowd ambience.

Metadata: before committing a new export, remove the personal account fields Suno writes into the ID3 tag
(artist `TPE1` = account name, song-page link `WOAS`). Removing them invalidates Suno's C2PA block
(`GEOB application/c2pa`, it signs every other byte of the file), so remove that block too. Keep the title,
the "made with suno; created=...; id=..." comments and the audio frames unchanged; do not re-encode.

All tracks: **Instrumental ON**, 1–2 minutes, pick the take whose first bar starts on the beat
(cleaner loop).

## 1. `menu_music` — main menu, fighter select, results

- **Title:** Octagon Walkout
- **Style:**

```
dark cinematic trap, hybrid orchestral, heavy 808 bass, distorted electric guitar riffs, taiko drums, tense string ostinato, arena anthem, fight night walkout, epic build, 95 BPM, minor key, instrumental, no vocals, seamless loop
```

## 2. `battle_music` — during the fight (mixed quietly under the crowd)

- **Title:** Five Rounds
- **Style:**

```
aggressive industrial hip-hop beat, driving drums, gritty bass, short percussive synth stabs, minimal melody, relentless energy, combat sports highlight, 120 BPM, instrumental, no vocals, background music, loopable
```

## 3. `victory_music` (optional) — result screen

- **Title:** Champion
- **Style:**

```
triumphant epic rock anthem, stadium drums, soaring guitar lead, brass hits, champion celebration, short intro, 100 BPM, instrumental, no vocals
```
