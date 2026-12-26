# README screenshots

Every image in `docs/images` is made by one command. Close PASTA first, then run this from the repository root:

```powershell
powershell -ExecutionPolicy Bypass -File tools/screenshots/capture.ps1
```

It builds the tool and the loader, writes the images, and lists any image the README links to that is missing.
Use `-Preset debug` with Visual Studio 2022, `-SkipBuild` to capture again without building, and `-Output <folder>` to
write somewhere else.

To look over every tab after a menu change, without touching the README images, use `tools/dev/dev.sh menu`.

## How it works

- `tools/screenshots/main.cpp` links PASTA's own compiled objects and draws the real menu and overlay panels offscreen,
  at twice their normal size. The game does not have to run. If Counter-Strike 2 is installed, the ESP editor shows the
  real player model; otherwise it shows the built-in picture.
- The loader draws itself with sample data through its `-shot` and `-preview` options. It does not check for updates,
  download anything or start the game.
- Backgrounds are transparent, so the images fit GitHub's light and dark themes.

The settings, player names and configs in the images are samples. Your own settings are not read or changed. The Configs
page needs a real folder, so `C:\Users\Public\PASTA` is created for a moment and removed again. If that folder already
exists, it is left alone and that one image is skipped with an error.

The tool is not part of the normal build or of a release.

## When a page changes

Browsers and GitHub keep an image by its name, so visitors can see the old picture for a while after it is replaced.
When a picture changes a lot, give it a new name in the tool and in the README.

## Adding an image

Add a `set.page(...)` line in `capture_all()`. It takes the file name, the page, the sub-tab and, optionally, the
position of a row whose settings should be open. Loader screens are listed in `capture.ps1`.
