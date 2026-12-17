#!/usr/bin/env python3
"""Bitmap to BIN (Windows window app) for e-paper: 1 bit per pixel, MSB first.
Same layout as image2cpp (Horizontal, 1 bit per pixel). 48x48 -> 288 bytes.

Install:  pip install pillow      (tkinter is included with Python for Windows)
Start:    double-click, or  python bitmap2bin_gui.py
          (rename to .pyw to start without a black console window)
"""
import os
import tkinter as tk
from tkinter import filedialog, messagebox, ttk

from PIL import Image, ImageOps, ImageTk

PREVIEW_PX = 384  # size of the preview in screen pixels


def load_source(path):
    """Read the image, put transparency on white, convert to grayscale."""
    img = Image.open(path).convert("RGBA")
    white = Image.new("RGBA", img.size, (255, 255, 255, 255))
    return Image.alpha_composite(white, img).convert("L")


def make_canvas(source, size, flip):
    """Scale keeping proportions and center on a white canvas."""
    img = ImageOps.contain(source, (size, size))
    canvas = Image.new("L", (size, size), 255)
    canvas.paste(img, ((size - img.width) // 2, (size - img.height) // 2))
    if flip:
        canvas = ImageOps.mirror(canvas)
    return canvas


def make_bits(canvas, threshold, light_is_1):
    size = canvas.width
    px = canvas.load()
    bits = []
    for y in range(size):
        row = []
        for x in range(size):
            dark = px[x, y] < threshold
            if light_is_1:
                row.append(0 if dark else 1)
            else:
                row.append(1 if dark else 0)
        bits.append(row)
    return bits


def bits_to_bytes(bits):
    data = bytearray()
    for row in bits:
        for x0 in range(0, len(row), 8):
            byte = 0
            for b in row[x0:x0 + 8]:
                byte = (byte << 1) | b
            data.append(byte)
    return bytes(data)


class App(tk.Tk):
    def __init__(self):
        super().__init__()
        self.title("Bitmap to BIN builder for the ESP-GPS logos")
        self.resizable(False, False)

        self.path = None
        self.source = None
        self.data = b""
        self.photo = None

        self.var_threshold = tk.IntVar(value=128)
        self.var_flip = tk.BooleanVar(value=True)
        self.var_light = tk.BooleanVar(value=True)
        self.var_size = tk.IntVar(value=48)

        self._build()
        self.slider.set(128)  # only after building, because this calls _threshold
        self._refresh()

    def _build(self):
        left = ttk.Frame(self, padding=12)
        left.grid(row=0, column=0, sticky="ns")
        right = ttk.Frame(self, padding=(0, 12, 12, 12))
        right.grid(row=0, column=1)

        ttk.Button(left, text="Choose image...", command=self.choose).pack(fill="x")
        self.lbl_file = ttk.Label(left, text="(no image)", width=30, wraplength=220)
        self.lbl_file.pack(anchor="w", pady=(4, 12))

        ttk.Label(left, text="Threshold (0-255)").pack(anchor="w")
        self.slider = ttk.Scale(left, from_=0, to=255, orient="horizontal", length=220,
                                command=self._threshold)
        self.slider.pack(fill="x")
        self.lbl_threshold = ttk.Label(left, text="128")
        self.lbl_threshold.pack(anchor="w", pady=(0, 12))

        ttk.Checkbutton(left, text="Flip horizontally", variable=self.var_flip,
                        command=self._refresh).pack(anchor="w")
        ttk.Checkbutton(left, text="Bit 1 = light (image2cpp default)",
                        variable=self.var_light, command=self._refresh).pack(anchor="w", pady=(4, 12))

        row = ttk.Frame(left)
        row.pack(anchor="w", pady=(0, 12))
        ttk.Label(row, text="Size:").pack(side="left")
        ttk.Spinbox(row, from_=8, to=128, increment=8, width=5, textvariable=self.var_size,
                    command=self._refresh).pack(side="left", padx=6)
        ttk.Label(row, text="x same height").pack(side="left")
        self.var_size.trace_add("write", lambda *a: self._refresh())

        self.lbl_info = ttk.Label(left, text="")
        self.lbl_info.pack(anchor="w", pady=(0, 12))

        ttk.Button(left, text="Save as .bin...", command=self.save).pack(fill="x")

        self.canvas = tk.Canvas(right, width=PREVIEW_PX, height=PREVIEW_PX,
                                bg="white", highlightthickness=1, highlightbackground="#888")
        self.canvas.pack()
        ttk.Label(right, text="Preview is flipped and inverted (white = bit 1)",
                  foreground="#555").pack(anchor="w", pady=(4, 0))

    def _threshold(self, value):
        self.var_threshold.set(int(float(value)))
        self.lbl_threshold.config(text=str(self.var_threshold.get()))
        self._refresh()

    def choose(self):
        path = filedialog.askopenfilename(
            title="Choose an image",
            filetypes=[("Images", "*.png *.bmp *.jpg *.jpeg *.gif *.webp"), ("All files", "*.*")])
        if not path:
            return
        try:
            self.source = load_source(path)
        except Exception as e:
            messagebox.showerror("Error", f"Cannot open the image:\n{e}")
            return
        self.path = path
        self.lbl_file.config(text=os.path.basename(path))
        self._refresh()

    def _size(self):
        try:
            n = int(self.var_size.get())
        except (tk.TclError, ValueError):
            return None
        return n if 8 <= n <= 128 and n % 8 == 0 else None

    def _refresh(self):
        size = self._size()
        if size is None:
            self.lbl_info.config(text="Size must be divisible by 8 (8-128)")
            return
        if self.source is None:
            self.canvas.delete("all")
            self.data = b""
            self.lbl_info.config(text="")
            return
        canvas = make_canvas(self.source, size, self.var_flip.get())
        bits = make_bits(canvas, self.var_threshold.get(), self.var_light.get())
        self.data = bits_to_bytes(bits)

        # preview as the display shows it: flipped horizontally and inverted
        # (bit 1 = white, bit 0 = black)
        image = Image.new("L", (size, size))
        image.putdata([255 if b else 0 for row in bits for b in row])
        image = ImageOps.mirror(image)
        scale = max(1, PREVIEW_PX // size)
        image = image.resize((size * scale, size * scale), Image.NEAREST)
        self.photo = ImageTk.PhotoImage(image)
        self.canvas.delete("all")
        x = (PREVIEW_PX - image.width) // 2
        y = (PREVIEW_PX - image.height) // 2
        self.canvas.create_image(x, y, anchor="nw", image=self.photo)
        self.lbl_info.config(text=f"{size} x {size} pixels = {len(self.data)} bytes")

    def save(self):
        if not self.data:
            messagebox.showinfo("Save as Logo1.bin or Logo2.bin", "Choose an image first.")
            return
        default = os.path.splitext(os.path.basename(self.path))[0] + ".bin"
        path = filedialog.asksaveasfilename(
            title="Save as", defaultextension=".bin", initialfile=default,
            initialdir=os.path.dirname(self.path), filetypes=[("BIN file", "*.bin")])
        if not path:
            return
        with open(path, "wb") as f:
            f.write(self.data)
        messagebox.showinfo("Saved", f"{os.path.basename(path)}\n{len(self.data)} bytes")


if __name__ == "__main__":
    App().mainloop()