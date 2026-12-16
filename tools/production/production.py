"""Windows production station. Start with no arguments, or --check PACKAGE."""
import os
import sys
import threading
import tkinter as tk
from pathlib import Path
from queue import Queue
from tkinter import filedialog, messagebox, ttk

from station import LOG, Package, PROBE_SHA, REV, SWD, program, version


class Station:
    def __init__(self, root):
        self.root, self.responses = root, Queue()
        self.target = self.package = None
        self.busy = False
        root.title("Campertronic   ·   Produktion")
        root.resizable(False, False)
        root.protocol("WM_DELETE_WINDOW", self.close)
        root.configure(bg="#143348")
        tk.Label(root, text="CAMPERTRONIC     /     LED-DIMMER     •     SWD",
                 bg="#143348", fg="#98e1cf", font=("Segoe UI", 11, "bold"),
                 padx=24, pady=17).pack(anchor="w")
        body = ttk.Frame(root, padding=24)
        body.pack(fill="both")
        self.probe, self.rev = tk.StringVar(), tk.StringVar()
        self.package_label, self.board = tk.StringVar(value="Kein Paket gewählt"), tk.StringVar()
        self.state = tk.StringVar(value="Ohne Last prüfen. SWD unter Reset benötigt NRST.")
        for i, title in enumerate(("1    Firmwarepaket", "2    ST-LINK und Zielgerät", "3    Platinenaufdruck bestätigen")):
            ttk.Label(body, text=title, font=("Segoe UI", 11, "bold")).grid(
                row=i*3, column=0, columnspan=2, sticky="w", pady=(10 if i else 0, 6))
        ttk.Label(body, textvariable=self.package_label, width=52).grid(row=1, column=0, sticky="w")
        self.pick = ttk.Button(body, text="Paket wählen …", command=self.choose)
        self.pick.grid(row=1, column=1, sticky="ew")
        ttk.Label(body, text="Das Paket und SHA256SUMS.txt müssen im selben Ordner liegen.").grid(
            row=2, column=0, columnspan=2, sticky="w", pady=5)
        self.combo = ttk.Combobox(body, state="readonly", textvariable=self.probe, width=43)
        self.combo.grid(row=4, column=0, sticky="w")
        self.combo.bind("<<ComboboxSelected>>", lambda _: self.clear())
        self.refresh = ttk.Button(body, text="ST-LINK suchen", command=self.discover)
        self.refresh.grid(row=4, column=1, sticky="ew")
        ttk.Label(body, textvariable=self.board, font=("Consolas", 10)).grid(
            row=5, column=0, sticky="w", pady=10)
        self.read = ttk.Button(body, text="Ziel lesen", command=self.inspect)
        self.read.grid(row=5, column=1, sticky="ew")
        ttk.Label(body, text="Revision von der Platine eingeben oder scannen. Beispiel 0.6.1").grid(
            row=7, column=0, columnspan=2, sticky="w")
        self.entry = ttk.Entry(body, textvariable=self.rev, width=20, font=("Consolas", 12))
        self.entry.grid(row=8, column=0, sticky="w", pady=10)
        self.flash = ttk.Button(body, text="Programmieren …", command=self.confirm)
        self.flash.grid(row=8, column=1, sticky="ew")
        ttk.Separator(body).grid(row=9, column=0, columnspan=2, sticky="ew", pady=10)
        self.result = tk.Label(body, textvariable=self.state, anchor="w", justify="left",
                               padx=12, pady=12, wraplength=480, bg="#e4eef2", fg="#143348")
        self.result.grid(row=10, column=0, columnspan=2, sticky="ew")
        ttk.Button(body, text="Protokollordner öffnen", command=self.logs).grid(
            row=11, column=0, sticky="w", pady=(14, 0))
        self.rev.trace_add("write", lambda *_: self.buttons())
        self.clear()
        folder = Path(sys.executable).parent if getattr(sys, "frozen", False) else Path(__file__).parent
        packages = list(folder.glob("*.ldprod"))
        if len(packages) == 1:
            self.load(packages[0])

    def logs(self):
        LOG.parent.mkdir(parents=True, exist_ok=True)
        os.startfile(LOG.parent)

    def close(self):
        if not self.busy:
            self.root.destroy()

    def buttons(self):
        for b in (self.refresh, self.pick):
            b.configure(state="disabled" if self.busy else "normal")
        self.combo.configure(state="disabled" if self.busy else "readonly")
        self.entry.configure(state="disabled" if self.busy or not self.target else "normal")
        self.read.configure(state="normal" if self.probe.get() and not self.busy else "disabled")
        ok = self.package and self.target and self.rev.get().strip() == REV
        self.flash.configure(state="normal" if ok and not self.busy else "disabled")

    def status(self, text, color="#e4eef2"):
        self.state.set(text)
        self.result.configure(bg=color)

    def clear(self):
        self.target = None
        self.board.set("Kein Ziel geprüft")
        self.rev.set("")
        self.buttons()

    def choose(self):
        filename = filedialog.askopenfilename(filetypes=[("Produktionspaket", "*.ldprod")])
        if filename:
            self.load(Path(filename))

    def load(self, path):
        self.clear()
        self.package = None
        try:
            p = self.package = Package.load(path)
            self.package_label.set(f"Rev. {REV}    •    Firmware {version(p.app)}    •    Bootloader {version(p.boot)}")
            self.status("Paket geprüft. ST-LINK suchen und Ziel ohne Last lesen.")
        except Exception as exc:
            self.package_label.set("Paket abgelehnt")
            self.status(str(exc), "#ffdfda")

    def run(self, action, callback, text):
        self.busy = True
        self.buttons()
        self.status(text)

        def worker():
            try:
                self.responses.put((True, action()))
            except Exception as exc:
                self.responses.put((False, str(exc)))

        def poll():
            if self.responses.empty():
                self.root.after(100, poll)
                return
            ok, value = self.responses.get()
            self.busy = False
            if ok:
                callback(value)
            else:
                self.clear()
                self.status("Abbruch · " + value, "#ffdfda")
            self.buttons()

        threading.Thread(target=worker).start()
        self.root.after(100, poll)

    def discover(self):
        self.clear()
        self.probe.set("")
        self.combo.configure(values=[])

        def found(probes):
            self.combo.configure(values=probes)
            if len(probes) == 1:
                self.probe.set(probes[0])
            self.status("ST-LINK auswählen und Ziel lesen." if probes else "Kein ST-LINK gefunden.")
        self.run(SWD.list_probes, found, "Suche ST-LINK …")

    def inspect(self):
        self.clear()
        probe = self.probe.get()

        def show(t):
            self.target = t
            self.board.set(f"UID   {t.uid.hex().upper()}\nS/N   {t.serial}")
            if t.blank or t.sha == PROBE_SHA:
                state = "Flash leer." if t.blank else "Diagnosebuild erkannt."
                self.status(state + " Die Revision ist nur am Platinenaufdruck erkennbar.")
            else:
                self.status("Gespeicherte Rev. 0.6.1 und UID geprüft. Erneutes Flashen ersetzt die Firmware.")
            self.buttons()
            self.entry.focus_set()
        self.run(lambda: SWD(probe).inspect(), show, "Lese STM32 und Flash über SWD …")

    def confirm(self):
        t, p, rev = self.target, self.package, self.rev.get().strip()
        if self.busy or not t or not p or rev != REV or t.probe != self.probe.get():
            return
        action = "Erstprogrammierung" if t.blank else "Bestehende Firmware überschreiben"
        if not messagebox.askyesno(action, f"LED-Dimmer Rev. {REV} · S/N {t.serial}\n"
                                   f"Bootloader {version(p.boot)} und Firmware {version(p.app)} schreiben?\n\n"
                                   "Ziel ohne Last angeschlossen lassen. Das Gerät startet neu.", default="no"):
            return

        def done(_):
            self.clear()
            self.status(f"S/N {t.serial} · Flash verifiziert und Reset angefordert. Funktionstest noch offen.", "#cef1df")
        self.run(lambda: program(SWD(t.probe), t, p, rev), done,
                 "Prüfe UID, programmiere und lese den Flash zurück. Nicht trennen.")


if __name__ == "__main__":
    if len(sys.argv) == 3 and sys.argv[1] == "--check":
        Package.load(sys.argv[2])
    else:
        window = tk.Tk()
        Station(window)
        window.mainloop()
