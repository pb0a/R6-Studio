# Content creators

Each file here is one content creator under **Best settings › Content creators**.

- `name.ini`: their whole GameSettings.ini. "Use in my game" then offers every setting in it, not only the sensitivity.
- `name.json` or `name.txt`: only the sensitivity values.
- `name.meta.json` (optional, next to an .ini or .txt): `{ "name": "Shown name", "dpi": 800, "source": { "name": "YouTube", "url": "https://..." } }`

A GameSettings.ini never holds the mouse DPI, so without a `dpi` it is shown as "?".
Run `build.ps1 -Release` afterwards.
