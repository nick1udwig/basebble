# Basebble

Basebble is a touch-first baseball scorekeeper for Repebble core watches.

## Features

- Start a game as home or away.
- Optionally name a game with dictation.
- Track score by half-inning with hardware buttons or touch controls.
- Undo the last active-game action.
- End games with confirmation.
- Review finished games with inning-by-inning and final scores.
- Archive, unarchive, name, or delete saved games from the list.

## Build

```bash
npm test
npm run build:watch
```

The built watch package is `build/basebble.pbw`.

## Deploy To Phone

```bash
npm run deploy:phone
```

Use `BASEBBLE_DRY_RUN=1 npm run deploy:phone` to check the deploy script without building or installing.

## Publishing

Publishing notes and listing copy are in [`docs/publishing.md`](docs/publishing.md) and [`docs/app-store-listing.md`](docs/app-store-listing.md).

## Privacy

Basebble stores game records locally on the watch and does not sync saved game data to a server. See [`docs/privacy.md`](docs/privacy.md).
