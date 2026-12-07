# Lumen OS Icons

Place `.png` icon files in this directory to have them automatically compiled into `kernel/icons_data.h` at build time via `tools/gen_icons.py`.

Supported icon names (lookup via `icon_get(name, &w, &h)`):
- `folder.png` — Folder icon (File Explorer)
- `file.png` — Generic file icon (File Explorer)
- `terminal.png` — Terminal app icon
- `browser.png` — Xenium OS Browser icon
- `settings.png` — Settings app icon
- `notes.png` — Notes app icon
- `music.png` — Music app icon
- `lumen.png` — Lumen OS Start / logo icon

Any 8-bit PNG (RGB, RGBA, Grayscale, or Indexed) is supported; images larger than 24x24 are automatically resized to 24x24 ARGB `uint32_t`.
