# MTB Rivals

A 3D fighting game for the browser (PC, gamepad, phone touch): 40 original fighters, 40 stages that change during the fight, and Arcade, Versus and Training modes, plus a hidden cheat menu. 3D fighters fight on wide 2D parallax stages, with a camera that tracks the action.

Inspired by classic 1990s arcade fighters (fast rounds, a block button, run, juggles, chains, a finale), with original characters, moves, names and art.

## Play

Open `dist/index.html` in a browser, or build it yourself:

```sh
npm install
npm run dev      # play at the printed local address
npm run build    # one self-contained dist/index.html
npm test         # engine tests
```

| | Player 1 | Player 2 | Gamepad |
|---|---|---|---|
| Move | W A S D | Arrows | D-pad / stick |
| Low / high punch | U / I | Num 4 / 5 (or `[` `]`) | X / Y |
| Low / high kick | J / K | Num 1 / 2 (or `;` `'`) | A / B |
| Block / run | L or Space / O | Num 0 / 6 (or `/` `.`) | R1 / R2 |

Cheat menu: on the main menu, press Down, Up, Left, Right, Block, Block, Run.

## Engine

- `src/core` is a deterministic simulation at 100 steps per second, with no graphics code: input history and motion reading, frame data, hitboxes, high/low/overhead blocking, throws and escapes, chains, special cancels, juggles with decay, combo scaling, projectiles and trades, counters, command grabs, teleports, rounds, timer, stage gameplay events and the finale.
- Same inputs give the same match every time, so replays can be verified (`Match.hash()`).
- `src/core/ai.js` is a CPU player with 5 levels. It uses the same inputs a player does.
- `src/render` uses three.js: procedural jointed fighters, 30-50 parallax layers per stage (64 at most), weather, stage events, bloom and hit effects.
- `src/audio` synthesises all sound live: effects, music for each stage theme, and an announcer.

## Add a fighter or a stage

- **Fighter:** add an entry to `ROSTER` in `src/core/roster.js`, with a name, an archetype, a look (body, colours, features) and 3-4 specials from `SPECIALS` in `src/core/moves.js`.
- **Stage:** add an entry to `STAGES` in `src/core/stages.js`, with a theme, time of day, weather and timed events.
- Menus, tests and the CPU pick up new entries automatically. `npm test` checks that no fighter has two specials on the same input.

## Honest limits

- The fighters are generated from shapes, not hand-modelled studio art.
- Stages are painted in code.
- Performance has not been measured on the target Windows PC (Ryzen AI 9 HX 470 / Radeon 890M) yet.
- The finale is a non-gory energy effect.

## Graphics: render and output resolution
Options → RENDER RES (720p, 1080p, 2K, 4K, 6K, 8K, 10K, 12K, 16K) and OUTPUT RES (SCREEN or any of those).
Render above output = downscale (supersampling: cleaner edges, finer detail; e.g. 12K → 4K or 12K → 1080p).
Render below output = upscale (faster, with light sharpening). Higher render resolutions also build fighters
with more triangles (about 11K per fighter at 720p up to about 256K–298K at 8K+) and sharper shadows.
The GPU's own limit caps the render size (shown as "GPU MAX"); if the GPU runs out of memory the game resets
to 1080p. 8K and above need a strong desktop GPU.

## Fighter data files
The 40 fighters are JSON files in `fighters/`, one per fighter. See `fighters/README.md`.
