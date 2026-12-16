"""20 x 10 mm, 8 dots/mm, one TSPL job per confirmation."""
import ctypes as c
from ctypes import wintypes as wt
import os
from pathlib import Path
import re
from tkinter import ttk, filedialog, messagebox
import tkinter as tk

from PIL import Image, ImageDraw, ImageFont, ImageTk
from station import require

Y_OFFSET = 8  # XP-370B, 8 dots/mm: shift artwork down 1 mm.

def render(profile, serial, pin=""):
    require(re.fullmatch("[0-9A-F]{5,12}", serial), "Seriennummer fehlt oder ungültig")
    require(not pin or re.fullmatch("[0-9]{6}", pin), "PIN benötigt genau sechs Ziffern")
    # Check actual monochrome dots, including descenders, before cropping.
    image = Image.new("1", (160, 100), 1)
    draw = ImageDraw.Draw(image)
    def line(text, y, size, bold=True):
        font = ImageFont.truetype(str(Path(os.environ["WINDIR"])/"Fonts"/
                                     ("arialbd.ttf" if bold else "arial.ttf")), size)
        left, top, right, bottom = font.getbbox(text)
        require(right-left <= 150 and bottom-top <= 17, "Text zu lang für 20 × 10 mm")
        draw.text((5-left, y + Y_OFFSET - top), text, font=font, fill=0)
    line(profile["title"], 4, 17)
    draw.line((5, 21 + Y_OFFSET, 154, 21 + Y_OFFSET), fill=0)
    line(f'{profile["code"]}   Rev {profile["rev"]}', 25, 15, False)
    line("SN  "+serial, 42, 16 if len(serial) <= 9 else 13)
    if pin:
        line("PIN  "+pin, 60, 17)
    else:
        line("Campertronic", 61, 12, False)
    require(image.crop((0, 80, 160, 100)).getextrema()[0] != 0, "Text überragt den unteren Rand")
    return image.crop((0, 0, 160, 80))


def tspl(image, gap):
    require(image.size == (160, 80) and image.mode == "1", "Falsches Raster")
    require(re.fullmatch(r"[0-5](?:[.][0-9])?", gap), "Abstand in mm eingeben, z. B. 2")
    return (f"SIZE 20 mm,10 mm\r\nGAP {gap} mm,0 mm\r\nDIRECTION 1\r\nREFERENCE 0,0\r\n"
            "CLS\r\nBITMAP 0,0,20,80,0,").encode("ascii") + image.tobytes() + b"\r\nPRINT 1,1\r\n"


class Printer(c.Structure):
    _fields_ = [("name", wt.LPWSTR), ("server", wt.LPWSTR), ("flags", wt.DWORD)]


class Doc(c.Structure):
    _fields_ = [("name", wt.LPWSTR), ("file", wt.LPWSTR), ("datatype", wt.LPWSTR)]


def queues():
    api = c.WinDLL("winspool.drv", use_last_error=True)
    needed, count = wt.DWORD(), wt.DWORD()
    api.EnumPrintersW(6, None, 4, None, 0, c.byref(needed), c.byref(count))
    if not needed.value:
        return []
    buf = c.create_string_buffer(needed.value)
    if not api.EnumPrintersW(6, None, 4, buf, len(buf), c.byref(needed), c.byref(count)):
        raise c.WinError(c.get_last_error())
    rows = c.cast(buf, c.POINTER(Printer))
    return [rows[i].name for i in range(count.value)]


def submit(name, data):
    require(name in queues(), "Windows-Drucker auswählen")
    api = c.WinDLL("winspool.drv", use_last_error=True)
    handle, written = wt.HANDLE(), wt.DWORD()
    def check(ok):
        if not ok:
            raise c.WinError(c.get_last_error())
    check(api.OpenPrinterW(c.c_wchar_p(name), c.byref(handle), None))
    try:
        job = api.StartDocPrinterW(handle, 1, c.byref(Doc("Campertronic 20x10", None, "RAW")))
        check(job)
        try:
            check(api.StartPagePrinter(handle))
            check(api.WritePrinter(handle, c.create_string_buffer(data), len(data), c.byref(written)))
            require(written.value == len(data), "Druckdaten unvollständig")
            check(api.EndPagePrinter(handle))
            check(api.EndDocPrinter(handle))
        except Exception:
            api.AbortPrinter(handle)
            raise
        return job
    finally:
        api.ClosePrinter(handle)


class LabelPanel:
    def __init__(self, body):
        self.body = body
        self.serial, self.pin, self.gap = tk.StringVar(), tk.StringVar(), tk.StringVar(value="2")
        self.enabled = tk.BooleanVar()
        self.preview = ttk.Label(body)
        self.preview.pack(pady=8)
        row = ttk.Frame(body)
        row.pack(fill="x")
        ttk.Label(row, text="Seriennummer").pack(side="left")
        ttk.Entry(row, textvariable=self.serial, width=15).pack(side="left", padx=8)
        ttk.Checkbutton(row, text="PIN am Gerät bestätigt", variable=self.enabled,
                        command=self.toggle).pack(side="left")
        self.secret = ttk.Entry(row, textvariable=self.pin, width=9, show="*", state="disabled")
        self.secret.pack(side="left", padx=8)
        ttk.Label(body, text="Die PIN wird nur gedruckt. Sie wird hier nicht im Gerät gesetzt.").pack(pady=6)
        tools = ttk.Frame(body)
        tools.pack(fill="x")
        self.printer = ttk.Combobox(tools, state="readonly", width=33)
        self.printer.pack(side="left")
        ttk.Button(tools, text="Suchen", command=self.refresh).pack(side="left", padx=6)
        ttk.Label(tools, text="Lücke (mm)").pack(side="left")
        ttk.Entry(tools, textvariable=self.gap, width=5).pack(side="left", padx=4)
        actions = ttk.Frame(body)
        actions.pack(pady=10)
        for label, mode in (("PNG speichern", "png"), ("TSPL speichern", "prn"), ("1 Etikett drucken …", "print")):
            ttk.Button(actions, text=label, command=lambda m=mode: self.output(m)).pack(side="left", padx=4)
        self.notice = ttk.Label(body, wraplength=480)
        self.notice.pack()
        self.refresh()
        for v in (self.serial, self.pin):
            v.trace_add("write", lambda *_: self.update())

    def refresh(self):
        try:
            names = queues()
            self.printer.set("")
            self.printer.configure(values=names)
            self.notice.configure(text="Xprinter im TSPL-Etikettenmodus auswählen.")
        except Exception as exc:
            self.notice.configure(text=str(exc))

    def reset(self, profile, serial=""):
        self.profile = profile
        self.enabled.set(False)
        self.toggle()
        self.serial.set(serial)
        self.notice.configure(text="20 × 10 mm · XP-370B · " + ("Seriennummer übernommen" if serial else "Musternummer in der Vorschau"))

    def toggle(self):
        self.pin.set("")
        self.secret.configure(state="normal" if self.enabled.get() else "disabled")
        self.update()

    def image(self, demo=False):
        serial = self.serial.get().strip().upper()
        if demo and not serial:
            serial = "00000000"
        if self.enabled.get() and not demo:
            require(self.pin.get(), "Bestätigte PIN fehlt")
        return render(self.profile, serial, self.pin.get() if self.enabled.get() else "")

    def update(self):
        try:
            img = self.image(True)
            self.photo = ImageTk.PhotoImage(img.resize((400, 200), Image.Resampling.NEAREST))
            self.preview.configure(image=self.photo, text="")
            self.notice.configure(text="Vorschau mit Musternummer" if not self.serial.get().strip()
                                  else "Vor Ausgabe Seriennummer und Revision prüfen.")
        except ValueError as exc:
            self.preview.configure(image="", text=str(exc))

    def output(self, mode):
        try:
            img = self.image()
            data = tspl(img, self.gap.get().replace(",", "."))
            if self.enabled.get() and not messagebox.askyesno("PIN sichtbar",
                    "Die PIN ist auf dem Etikett, in Exportdateien oder im Druckauftrag lesbar. Fortfahren?",
                    default="no"):
                return
            if mode == "print":
                name = self.printer.get()
                require(name, "Drucker auswählen")
                if not messagebox.askyesno("TSPL-Rohdruck", f"Ein Etikett an {name} senden?\n"
                                           "Nur für TSPL-Etikettendrucker.", default="no"):
                    return
                job = submit(name, data)
                self.notice.configure(text=f"Druckauftrag {job} an Windows übergeben.")
            else:
                filename = filedialog.asksaveasfilename(defaultextension="."+mode,
                    filetypes=[(mode.upper(), "*."+mode)])
                if not filename:
                    return
                if mode == "png":
                    img.save(filename, format="PNG", dpi=(203.2, 203.2))
                else:
                    Path(filename).write_bytes(data)
                self.notice.configure(text="Datei gespeichert.")
        except Exception as exc:
            messagebox.showerror("Etikett", str(exc))
