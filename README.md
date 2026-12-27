# R6 Studio

**Change your Rainbow Six Siege sensitivity and settings on every account at once.** Free Windows app, one file, nothing to install.

### [Download R6 Studio](https://github.com/pb0a/R6-Studio/releases/latest/download/R6.STUDIO.exe)

![The Home page, showing your sensitivity in cm](docs/screenshots/home.png)

## What it does

- **Shows your sens as one number.** How many cm you move your mouse for a full turn, for hipfire and for every scope.
- **Changes all your accounts together.** Sensitivity, scopes, FOV, resolution and aspect ratio, without opening the game.
- **Makes your sens faster or slower.** Move one slider, or switch to another DPI or multiplier and keep the same feel.
- **Has settings from 46 pros and 53 content creators.** Compare them with yours, then use them or copy them to your presets.
- **Saves presets.** Import and export them, or keep a whole settings file.
- **Community.** See the settings other players posted and share your own. You only need a username.
- **Recommended buys.** Gear other players like, with links.
- **Looks how you want.** 20 themes, your own colours and a background picture.
- **Updates itself.** You can also go back to an older version.

![Best settings, a list of pros and content creators](docs/screenshots/best-settings.png)

![Community, settings other players shared](docs/screenshots/community.png)

## How to get it

1. Download `R6.STUDIO.exe` from the link above and open it.
2. Windows may say "Windows protected your PC", because the app isn't signed with a paid certificate. Press **More info**, then **Run anyway**.
3. Set your mouse DPI on Home. Siege doesn't save it, so the app has to ask.

You need 64-bit Windows 10 (version 1809 or newer) or Windows 11. If Smart App Control is on in Windows 11, it blocks unsigned apps like this one.

## Is it safe for my account?

R6 Studio only edits `GameSettings.ini`, the settings file Siege keeps in your Documents folder. It doesn't touch the game itself, its memory or the anti-cheat. It makes a backup before every change, and you can undo it.

## What it sends

- **To the R6 Studio server:** that the app is open, its version, a random number so you're counted once, and your username if you posted. It also checks for updates. Community and Recommended buys load when you open them, and only what you post is shared.
- **To fatassboa.com:** the IDs of your Siege accounts, to show their names instead of "Account 1".

You can turn off the "app is open" message, the account names and the automatic updates in the app.

## Build it yourself

You need Windows, CMake, Ninja and Qt 6.8.3 with MinGW 13.1, in `C:\Qt`. Then run:

```
powershell -ExecutionPolicy Bypass -File build.ps1 -Release
```

That builds the app, runs the tests and puts the single exe in `release\`. A copy you build still updates itself to the official version; [How R6 Studio works](docs/TECHNICAL.md) says how to turn that off and explains the code. The server behind Community and updates isn't in this repository.

## Credits

Made by Boa: [larp.ink/b](https://larp.ink/b). Free, and it always will be.

Built with [Qt 6](https://www.qt.io/) (LGPL). Letters: Sofia Sans (SIL Open Font License). Where each pro's and creator's settings come from is shown in the app.

Not made or approved by Ubisoft.
