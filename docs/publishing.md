# Publishing Notes

## App Icon

Use [`assets/basebble-icon.png`](../assets/basebble-icon.png) as the app store submission icon.

The watch menu icon is [`resources/basebble-menu-icon.png`](../resources/basebble-menu-icon.png), generated from [`assets/basebble-icon-source.svg`](../assets/basebble-icon-source.svg).

## Build

Build the watch package with:

```bash
npm run build:watch
```

The PBW is written to:

```bash
build/basebble.pbw
```

## Local Preflight

Before publishing, run:

```bash
npm test
npm run build:watch
```

For a paired phone install:

```bash
npm run deploy:phone
```

## Store Listing

Use [`docs/app-store-listing.md`](./app-store-listing.md) for listing metadata, description text, icon path, and screenshots.

## Privacy

Use [`docs/privacy.md`](./privacy.md) if the store asks for a privacy note.

## Screenshots

The current listing screenshots were captured from the `emery` and `gabbro` emulators after exercising the top four publication states:

- new-game setup
- active-game scoring
- saved-game action reveal
- finished-game summary
