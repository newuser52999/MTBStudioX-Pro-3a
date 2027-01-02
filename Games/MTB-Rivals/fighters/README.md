# Fighter data files

Each fighter is one JSON file here: `fighters/<id>.json`. You (or your AI) can edit a file or add a new one,
then run:

```
npm run fighters     # validate every file and regenerate src/core/roster.data.js
npm run build        # does the same, then builds dist/index.html
npm test             # validation + all engine tests
```

If a file has a mistake, nothing is written and each problem is listed with its file name and field.

## Format

```json
{
  "id": "brann",                 // 2–16 lowercase letters/digits; the file must be named brann.json
  "name": "BRANN",               // up to 12 characters, shown in menus
  "title": "Highland Axe",       // up to 24 characters
  "archetype": "brute",          // striker | ninja | brute | grappler | mystic (sets base stats, normals, chains)
  "order": 2,                    // optional: position on the select screen
  "stats": { "health": 1200 },   // optional overrides: walk 2–7, back 1.5–6, health 600–1500, dmg 0.6–1.5, jump 16–32
  "look": {
    "height": 1.08,              // 0.8–1.3
    "build": "heavy",            // slim | athletic | heavy
    "skin": "#d9a77f", "main": "#2f5d3a", "accent": "#8a1c1c", "glow": "#ffcc66",
    "features": ["kilt", "axe", "beard", "longHair", "furCloak", "sporran"]
  },
  "specials": [                  // 1–6 moves; the first one decides the Super (projectile = beam, else rush)
    { "move": "axeToss" },
    { "move": "dashStrike", "vx": 16 }
  ]
}
```
(Comments above are for explanation only; real JSON files have no comments.)

## Features
abdomen, armor, axe, bald, beard, cape, chains, chitin, circuitry, claws, crystal, furCloak, glowEyes, helmet, hood,
horns, insectHead, kilt, longHair, mask, palmEmitter, robotic, shoulderPods, spiderLegs, sporran, staff, sword, tail, wings

## Special moves and their settings
| move | settings (range) |
|---|---|
| bolt, lowBolt, spear | color, dmg 20–200, speed 4–20 |
| freeze | color, speed 4–20 |
| missiles | color, count 1–12, dmg 5–80, speed 4–20 |
| axeToss, groundPound | color, dmg 20–200 |
| dashStrike, diveKick, slide | dmg 20–200, vx 6–24 |
| rising | dmg 20–200 |
| spin | dmg 5–60, hits 1–10, vx 0–16 |
| grab | dmg 50–300 |
| counter | dmg 20–250 |
| teleport | strike true/false |
| legStorm | none |

Colours are `"#rrggbb"`. The exact rules live in `tools/fighters.mjs` (`SCHEMA`), and `tests/fighters.test.js` checks them.
