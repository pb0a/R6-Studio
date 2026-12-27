# Recommended settings

Configurations in this folder appear in **Pro Settings › Recommended Settings** for everyone who uses this build of R6 STUDIO.

Add a configuration by dropping one of these files here (no code changes needed), then run `build.ps1 -Release`:

- `my-config.ini` – a GameSettings.ini (or a snippet with an `[INPUT]` section). Sensitivity, multiplier, ADS, FOV and resolution are read from it.
- `my-config.txt` – plain text such as `DPI: 800`, `Horizontal: 10`, `Vertical: 10`, `Multiplier: 0.02`, `ADS 1x: 50`, `FOV: 84`.
- `my-config.json` – an R6 STUDIO profile (`"format": "r6studio-profile"`), e.g. exported from the app.

Optional: `my-config.meta.json` next to an `.ini` or `.txt` file sets the title, description and the values a GameSettings.ini cannot contain:

```json
{ "name": "Balanced 800 DPI", "description": "Good starting point for most players.", "dpi": 800, "source": { "name": "R6 STUDIO" } }
```

Users can also add their own configurations from inside the app; those are stored in `%APPDATA%\R6 STUDIO\profiles\recommended`.
