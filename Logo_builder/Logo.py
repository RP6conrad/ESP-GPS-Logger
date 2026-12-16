#!/usr/bin/env python3
"""Bitmap naar BIN (Windows-venster) voor e-paper: 1 bit per pixel, MSB eerst.
Zelfde indeling als image2cpp (Horizontal, 1 bit per pixel). 48x48 -> 288 bytes.

Installeren:  pip install pillow      (tkinter zit standaard in Python voor Windows)
Starten:      dubbelklik, of  python bitmap2bin_gui.py
              (hernoem naar .pyw om zonder zwart consolevenster te starten)
"""
import os
import tkinter as tk
from tkinter import filedialog, messagebox, ttk

from PIL import Image, ImageOps, ImageTk

PREVIEW_PX = 384  # grootte van het voorbeeld in schermpixels


def laad_bron(pad):
    """Afbeelding inlezen, transparantie op wit leggen, naar grijswaarden."""
    img = Image.open(pad).convert("RGBA")
    wit = Image.new("RGBA", img.size, (255, 255, 255, 255))
    return Image.alpha_composite(wit, img).convert("L")


def maak_canvas(bron, size, flip):
    """Schalen met behoud van verhoudingen en centreren op wit canvas."""
    img = ImageOps.contain(bron, (size, size))
    canvas = Image.new("L", (size, size), 255)
    canvas.paste(img, ((size - img.width) // 2, (size - img.height) // 2))
    if flip:
        canvas = ImageOps.mirror(canvas)
    return canvas


def maak_bits(canvas, threshold, licht_is_1):
    size = canvas.width
    px = canvas.load()
    bits = []
    for y in range(size):
        rij = []
        for x in range(size):
            donker = px[x, y] < threshold
            if licht_is_1:
                rij.append(0 if donker else 1)
            else:
                rij.append(1 if donker else 0)
        bits.append(rij)
    return bits


def bits_naar_bytes(bits):
    data = bytearray()
    for rij in bits:
        for x0 in range(0, len(rij), 8):
            byte = 0
            for b in rij[x0:x0 + 8]:
                byte = (byte << 1) | b
            data.append(byte)
    return bytes(data)


class App(tk.Tk):
    def __init__(self):
        super().__init__()
        self.title("Bitmap naar BIN")
        self.resizable(False, False)

        self.pad = None
        self.bron = None
        self.data = b""
        self.foto = None

        self.var_threshold = tk.IntVar(value=128)
        self.var_flip = tk.BooleanVar(value=False)
        self.var_licht = tk.BooleanVar(value=False)
        self.var_size = tk.IntVar(value=48)

        self._bouw()
        self.schuif.set(128)  # pas na het bouwen, want dit roept _drempel aan
        self._ververs()

    def _bouw(self):
        links = ttk.Frame(self, padding=12)
        links.grid(row=0, column=0, sticky="ns")
        rechts = ttk.Frame(self, padding=(0, 12, 12, 12))
        rechts.grid(row=0, column=1)

        ttk.Button(links, text="Afbeelding kiezen...", command=self.kies).pack(fill="x")
        self.lbl_bestand = ttk.Label(links, text="(geen afbeelding)", width=30, wraplength=220)
        self.lbl_bestand.pack(anchor="w", pady=(4, 12))

        ttk.Label(links, text="Drempel (0-255)").pack(anchor="w")
        self.schuif = ttk.Scale(links, from_=0, to=255, orient="horizontal", length=220,
                                command=self._drempel)
        self.schuif.pack(fill="x")
        self.lbl_drempel = ttk.Label(links, text="128")
        self.lbl_drempel.pack(anchor="w", pady=(0, 12))

        ttk.Checkbutton(links, text="Horizontaal spiegelen", variable=self.var_flip,
                        command=self._ververs).pack(anchor="w")
        ttk.Checkbutton(links, text="Bit 1 = licht (image2cpp-standaard)",
                        variable=self.var_licht, command=self._ververs).pack(anchor="w", pady=(4, 12))

        rij = ttk.Frame(links)
        rij.pack(anchor="w", pady=(0, 12))
        ttk.Label(rij, text="Grootte:").pack(side="left")
        ttk.Spinbox(rij, from_=8, to=128, increment=8, width=5, textvariable=self.var_size,
                    command=self._ververs).pack(side="left", padx=6)
        ttk.Label(rij, text="x zelfde hoogte").pack(side="left")
        self.var_size.trace_add("write", lambda *a: self._ververs())

        self.lbl_info = ttk.Label(links, text="")
        self.lbl_info.pack(anchor="w", pady=(0, 12))

        ttk.Button(links, text="Opslaan als .bin...", command=self.opslaan).pack(fill="x")

        self.canvas = tk.Canvas(rechts, width=PREVIEW_PX, height=PREVIEW_PX,
                                bg="white", highlightthickness=1, highlightbackground="#888")
        self.canvas.pack()
        ttk.Label(rechts, text="Zwart = bit 1 (zoals drawBitmap met GxEPD_BLACK)",
                  foreground="#555").pack(anchor="w", pady=(4, 0))

    def _drempel(self, waarde):
        self.var_threshold.set(int(float(waarde)))
        self.lbl_drempel.config(text=str(self.var_threshold.get()))
        self._ververs()

    def kies(self):
        pad = filedialog.askopenfilename(
            title="Kies een afbeelding",
            filetypes=[("Afbeeldingen", "*.png *.bmp *.jpg *.jpeg *.gif *.webp"), ("Alle bestanden", "*.*")])
        if not pad:
            return
        try:
            self.bron = laad_bron(pad)
        except Exception as e:
            messagebox.showerror("Fout", f"Kan de afbeelding niet openen:\n{e}")
            return
        self.pad = pad
        self.lbl_bestand.config(text=os.path.basename(pad))
        self._ververs()

    def _size(self):
        try:
            n = int(self.var_size.get())
        except (tk.TclError, ValueError):
            return None
        return n if 8 <= n <= 128 and n % 8 == 0 else None

    def _ververs(self):
        size = self._size()
        if size is None:
            self.lbl_info.config(text="Grootte moet deelbaar zijn door 8 (8-128)")
            return
        if self.bron is None:
            self.canvas.delete("all")
            self.data = b""
            self.lbl_info.config(text="")
            return
        canvas = maak_canvas(self.bron, size, self.var_flip.get())
        bits = maak_bits(canvas, self.var_threshold.get(), self.var_licht.get())
        self.data = bits_naar_bytes(bits)

        # voorbeeld: bit 1 = zwart, bit 0 = wit
        beeld = Image.new("L", (size, size))
        beeld.putdata([0 if b else 255 for rij in bits for b in rij])
        schaal = max(1, PREVIEW_PX // size)
        beeld = beeld.resize((size * schaal, size * schaal), Image.NEAREST)
        self.foto = ImageTk.PhotoImage(beeld)
        self.canvas.delete("all")
        x = (PREVIEW_PX - beeld.width) // 2
        y = (PREVIEW_PX - beeld.height) // 2
        self.canvas.create_image(x, y, anchor="nw", image=self.foto)
        self.lbl_info.config(text=f"{size} x {size} pixels = {len(self.data)} bytes")

    def opslaan(self):
        if not self.data:
            messagebox.showinfo("Opslaan", "Kies eerst een afbeelding.")
            return
        standaard = os.path.splitext(os.path.basename(self.pad))[0] + ".bin"
        pad = filedialog.asksaveasfilename(
            title="Opslaan als", defaultextension=".bin", initialfile=standaard,
            initialdir=os.path.dirname(self.pad), filetypes=[("BIN-bestand", "*.bin")])
        if not pad:
            return
        with open(pad, "wb") as f:
            f.write(self.data)
        messagebox.showinfo("Opgeslagen", f"{os.path.basename(pad)}\n{len(self.data)} bytes")


if __name__ == "__main__":
    App().mainloop()