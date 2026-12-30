# CSP Custom Colors

![CSP Custom Colors settings and interface](preview.png)

Adds custom interface colors to CLIP STUDIO PAINT on Windows (64-bit).

Unofficial add-on, not affiliated with or endorsed by Celsys. Made for CSP 5.2.2. Use it at your own risk.

The program file is not changed. The add-on takes the place of `osqp.dll`, a small helper library that CSP always loads,
and passes all its functions on to the original, which you rename to `osqp_orig.dll`.

## Download

[Direct download of osqp.dll](https://github.com/greypo/clip-studio-custom-colors/releases/latest/download/osqp.dll) or get it from [Releases](https://github.com/greypo/clip-studio-custom-colors/releases/latest).

## Install (Windows)

In `C:\Program Files\CELSYS\CLIP STUDIO 1.5\CLIP STUDIO PAINT\` (Windows asks for admin permission):

1. Close CSP.
2. Rename `osqp.dll` to `osqp_orig.dll`.
3. Copy the downloaded `osqp.dll` into the folder.
4. Start CSP. The settings window opens by itself the first time, about 5 seconds after start.
   Later, click the four-color icon in the Windows tray (it may be under the ^ arrow), or press
   **Ctrl+Shift+F12** or **Ctrl+Alt+Shift+K**.

To update the add-on, close CSP and replace only `osqp.dll`. Do not repeat the rename.

## Use

- **Profiles (left):** click one of the 40 built-in profiles, or one of your own, to use it.
- **Your own profiles:** set the colors, type a name, press **Save profile**. Fine-tuned colors are included.
  If you switch profiles without saving, your colors are kept as "Last unsaved colors".
- **Background / Text and icons / Accent:** recolor the whole interface at once.
- **Fine-tune list:** change any of the 77 colors. "Flash in CSP" blinks the selected color so you can see where it is used.
- Icons follow CSP's own theme: use "dark" profiles with CSP's dark theme and "light" ones with its light theme.

Files are in `%APPDATA%\CSP Custom Colors\`: `profiles.ini` holds your profiles (copy it to share or back up),
`colors.ini` holds the colors in use.

## Grid behind the canvas

A screen-fixed grid on the area around the canvas, on by default. At the bottom of the settings window:
**Grid behind the canvas** turns it on or off, **Opacity** sets how strong the lines are, **Spacing** the distance between them.
The line color is the background mixed with the text color, so it follows your profile.
It only changes what is shown, never the picture or saved files. Pixels of exactly the surround color inside a picture
would show the lines too. Tested with the dark theme.

## Remove

Delete `osqp.dll`, then rename `osqp_orig.dll` back to `osqp.dll`.

## Problems

- **CSP says `osqp_orig.dll` is missing:** step 2 was skipped. Do the rename, or undo as above.
- **It stopped working after a CSP update:** the update probably restored `osqp.dll`. Delete the old `osqp_orig.dll` and repeat the install.
- **Anything else:** read `%APPDATA%\CSP Custom Colors\log.txt`. No such file means the add-on was not loaded.

## Build

- **Windows:** install [llvm-mingw](https://github.com/mstorsjo/llvm-mingw), add its `bin` folder to PATH, run `build.ps1`.
- **Linux:** run `./build.sh` (needs clang, lld, llvm-dlltool and Wine's headers).

The result is `dist/osqp.dll`.
