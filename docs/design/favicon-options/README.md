# Retained favicon designs

- **B1: winged puppy** is the selected favicon. Original: `b1-winged-puppy.png`.
- **A2: angled car battery** is retained as an alternative. Original: `a2-angled-battery.png`.

The source PNGs are unchanged high-resolution design assets. Firmware embeds only `main/web/favicon.ico`: three transparent PNG-compressed frames (16, 32 and 48 pixels), 6771 bytes total. It is served directly from flash with a binary byte count and icon MIME type; no large source PNG or runtime image processing is needed.

Regenerate the selected icon from the repository root on Windows:

```powershell
./tools/package-favicon.ps1
```

The script uses the existing Windows System.Drawing assembly and requires no new package. To package A2 later, pass `-Source docs/design/favicon-options/a2-angled-battery.png`. Keep the unmodified originals for future choices.

Open `index.html` for the enlarged and actual 16/32px light/dark comparison. The exact original built-in imagegen prompts are in `PROMPTS.md`.
