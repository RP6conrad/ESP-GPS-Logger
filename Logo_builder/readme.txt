BITMAP TO BIN
=============

A small Windows program that converts a black-and-white image (for example a
48x48 logo) into a raw .bin file for an ESP32 e-paper display. The output uses
the same layout as image2cpp (Horizontal, 1 bit per pixel, MSB first), so a
48x48 image is exactly 288 bytes.

REQUIREMENTS
------------
- Python 3 for Windows (tkinter is included)
- Pillow:  pip install pillow

START
-----
  python bitmap2bin_gui_en.py

Rename the file to .pyw to start it without a console window.

HOW TO USE
----------
1. Click "Choose image..." and select a PNG, BMP, JPG, GIF or WEBP file.
   The image is scaled to fit (keeping proportions) and centered on a white
   canvas. Transparent areas become white.
2. Move the "Threshold" slider until the preview looks best.
3. Tick "Flip horizontally" and/or "Bit 1 = light" if needed.
4. Check the byte count under the options (48x48 = 288 bytes). For the ESP-GPS, 48x48 is mandatory !
5. Click "Save as .bin...". For the ESP-GPS, name as Logo1.bin (Board logo) and Logo2.bin (Sail logo) !

OPTIONS
-------
Threshold         0-255. Pixels darker than this value count as dark.
Flip horizontally Mirrors the image left to right (same as "Flip: horizontally"
                  in image2cpp).
Bit 1 = light     Off: dark pixel = bit 1. On: light pixel = bit 1
                  (image2cpp default).
Size              Canvas size in pixels, a multiple of 8 (8-128). Default 48.

PREVIEW
-------
The preview is shown flipped horizontally and inverted (white = bit 1), as the
display shows the bits. Use the two checkboxes until the preview looks right,
then save.

BUILD A .EXE (optional)
-----------------------
  pip install pyinstaller pillow
  py -m PyInstaller --onefile --windowed --name Bitmap2Bin bitmap2bin_gui_en.py

The result is in the "dist" folder.

USE ON THE ESP-GPS
----------------
Upload the Logo1.bin and Logo2.bin files to the SD card (in the root). 
When switched off, logos will appear in the sleep-screen. 
If nog Logo1.bin or Logo2.bin is found on the SD, the logos in the configuration are used.
