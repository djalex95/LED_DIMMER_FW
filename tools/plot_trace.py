#!/usr/bin/env python3
"""Shows the current curve of a 'trace' recording from the debug UART.

The firmware command ``trace <n> [ms] [us]`` prints a block like this::

    # trace CH1 IS_A samples=3700 duration_us=100012 rate_hz=37000 rsense=1500 kilis=3700
    # stop=duration adc_overruns=0 ('q' aborts the output)
    t_us,raw,mv,ma
    0,812,654,1613
    ...
    # end

This script reads such a block (several blocks give several charts), writes a
self-contained HTML page with an SVG chart (current in mA over time in ms, with
min/mean/max) and opens it in the browser. Only the Python standard library is
needed. Lines that are neither CSV samples nor '#' headers (prompt, echo, log
messages) are ignored, so the terminal output can be copied as it is.

Input, in this order: the file given as argument ('-' = stdin); otherwise stdin
if it is redirected; otherwise the clipboard (Windows: PowerShell Get-Clipboard).

Examples::

    & $py tools\\plot_trace.py                 # copied terminal text from the clipboard
    & $py tools\\plot_trace.py trace.txt       # writes trace.html next to it
    & $py tools\\plot_trace.py --mpl trace.txt # matplotlib window (if installed)
    & $py tools\\plot_trace.py --selftest      # synthetic PWM data -> HTML
"""
import argparse
import datetime
import html
import json
import math
import os
import re
import subprocess
import sys
import tempfile
import webbrowser

HEADER_RE = re.compile(r"#\s*trace\s+CH(\d)\s+IS_([AB])(.*)")
KEYVAL_RE = re.compile(r"(\w+)=([^\s]+)")
SAMPLE_RE = re.compile(r"^\s*(\d+),(\d+),(\d+),(\d+)\s*$")


class Trace:
    """One recording: header values and samples (t_us, raw, mv, ma)."""

    def __init__(self, channel=0, bts="?", info=None):
        self.channel = channel
        self.bts = bts
        self.info = dict(info or {})
        self.samples = []

    @property
    def ma(self):
        return [s[3] for s in self.samples]

    @property
    def t_ms(self):
        return [s[0] / 1000.0 for s in self.samples]

    def stats(self):
        ma = self.ma
        if not ma:
            return 0, 0.0, 0
        return min(ma), sum(ma) / len(ma), max(ma)

    def rate_hz(self):
        if len(self.samples) > 1:
            span = self.samples[-1][0] - self.samples[0][0]
            if span > 0:
                return (len(self.samples) - 1) * 1e6 / span
        try:
            return float(self.info.get("rate_hz", 0))
        except ValueError:
            return 0.0

    def title(self):
        if self.channel:
            return "CH%d (IS_%s)" % (self.channel, self.bts)
        return "Trace"


def parse(text):
    """Returns the list of traces found in @p text (samples without a header form one trace)."""
    traces = []
    current = None
    for line in text.splitlines():
        line = line.strip()
        m = HEADER_RE.search(line)
        if m:
            info = dict(KEYVAL_RE.findall(m.group(3)))
            current = Trace(int(m.group(1)), m.group(2), info)
            traces.append(current)
            continue
        if line.startswith("#"):
            if current is not None:
                for k, v in KEYVAL_RE.findall(line):
                    current.info.setdefault(k, v)
                if line.rstrip() in ("# end", "# aborted"):
                    current.info.setdefault("end", line[1:].strip())
            continue
        m = SAMPLE_RE.match(line)
        if m:
            if current is None:
                current = Trace()
                traces.append(current)
            current.samples.append(tuple(int(g) for g in m.groups()))
    return [t for t in traces if t.samples]


def read_clipboard():
    """Clipboard text (Windows: PowerShell, macOS: pbpaste, Linux: xclip/xsel), or '' if unavailable."""
    commands = []
    if os.name == "nt":
        commands.append(["powershell", "-NoProfile", "-NonInteractive", "-Command",
                         "[Console]::OutputEncoding=[Text.Encoding]::UTF8; Get-Clipboard -Raw"])
    elif sys.platform == "darwin":
        commands.append(["pbpaste"])
    else:
        commands += [["xclip", "-selection", "clipboard", "-o"], ["xsel", "-b", "-o"]]
    for cmd in commands:
        try:
            r = subprocess.run(cmd, capture_output=True, timeout=10)
        except (OSError, subprocess.SubprocessError):
            continue
        if r.returncode == 0:
            return r.stdout.decode("utf-8", errors="replace")
    return ""


# ------------------------------------------------------------------ chart

def nice_ticks(lo, hi, count=6):
    """Rounded tick values covering lo..hi (1/2/5 steps)."""
    if hi <= lo:
        hi = lo + 1
    raw = (hi - lo) / max(count - 1, 1)
    mag = 10 ** math.floor(math.log10(raw))
    step = next(m * mag for m in (1, 2, 2.5, 5, 10) if m * mag >= raw)
    start = math.floor(lo / step) * step
    ticks = []
    v = start
    while v <= hi + step * 1e-9:
        ticks.append(round(v, 10))
        v += step
    if ticks[-1] < hi:
        ticks.append(round(ticks[-1] + step, 10))
    return ticks


def fmt(v):
    return ("%.3f" % v).rstrip("0").rstrip(".") if isinstance(v, float) else str(v)


def svg_chart(trace, index):
    """SVG line chart of one trace (current in mA over time in ms)."""
    w, h = 960, 380
    ml, mr, mt, mb = 64, 20, 16, 48
    pw, ph = w - ml - mr, h - mt - mb
    t, ma = trace.t_ms, trace.ma
    xt = nice_ticks(0.0, max(t[-1], 0.001))
    yt = nice_ticks(0.0, max(max(ma), 1))
    x0, x1, y1 = xt[0], xt[-1], yt[-1]

    def X(v):
        return ml + (v - x0) / (x1 - x0) * pw

    def Y(v):
        return mt + ph - v / y1 * ph

    parts = ['<svg class="chart" viewBox="0 0 %d %d" role="img" aria-label="Current of %s over time" '
             'data-index="%d">' % (w, h, html.escape(trace.title()), index)]
    for v in yt:
        parts.append('<line class="grid" x1="%d" x2="%d" y1="%.1f" y2="%.1f"/>' % (ml, ml + pw, Y(v), Y(v)))
        parts.append('<text class="tick" x="%d" y="%.1f" text-anchor="end" dy="0.32em">%s</text>'
                     % (ml - 8, Y(v), fmt(v)))
    for v in xt:
        parts.append('<line class="grid" x1="%.1f" x2="%.1f" y1="%d" y2="%d"/>' % (X(v), X(v), mt, mt + ph))
        parts.append('<text class="tick" x="%.1f" y="%d" text-anchor="middle">%s</text>' % (X(v), mt + ph + 18, fmt(v)))
    parts.append('<line class="axis" x1="%d" x2="%d" y1="%d" y2="%d"/>' % (ml, ml + pw, mt + ph, mt + ph))
    parts.append('<text class="axis-title" x="%.1f" y="%d" text-anchor="middle">Time (ms)</text>' % (ml + pw / 2, h - 8))
    parts.append('<text class="axis-title" transform="translate(16 %.1f) rotate(-90)" text-anchor="middle">'
                 'Current (mA)</text>' % (mt + ph / 2))
    lo, mean, hi = trace.stats()
    yl = Y(mean)
    parts.append('<line class="ref" x1="%d" x2="%d" y1="%.1f" y2="%.1f"/>' % (ml, ml + pw, yl, yl))
    parts.append('<text class="ref-label" x="%d" y="%.1f" text-anchor="end" dy="-4">mean %.0f mA</text>'
                 % (ml + pw - 4, yl, mean))
    pts = " ".join("%.2f,%.2f" % (X(a), Y(b)) for a, b in zip(t, ma))
    parts.append('<polyline class="series" points="%s"/>' % pts)
    parts.append('<g class="hover" visibility="hidden"><line class="cross" y1="%d" y2="%d"/>'
                 '<circle r="4"/></g>' % (mt, mt + ph))
    parts.append('<rect class="hit" x="%d" y="%d" width="%d" height="%d" data-x0="%s" data-x1="%s" data-y1="%s"/>'
                 % (ml, mt, pw, ph, x0, x1, y1))
    parts.append("</svg>")
    return "".join(parts)


PAGE = """<!DOCTYPE html>
<html lang="en"><head><meta charset="utf-8">
<title>%(title)s</title>
<style>
:root { color-scheme: light; --surface:#ffffff; --plane:#f9f9f9; --ink:#191919; --ink2:#666666;
  --grid:#e7e7e7; --axis:#c2c2c2; --series:#257de0; --border:rgba(11,11,11,0.10); }
@media (prefers-color-scheme: dark) { :root { color-scheme: dark; --surface:#191919; --plane:#0b0b0b;
  --ink:#efefef; --ink2:#9c9c9c; --grid:#303030; --axis:#474747; --series:#338ced; --border:rgba(255,255,255,0.10); } }
body { margin:0; padding:24px; background:var(--plane); color:var(--ink);
  font:14px/1.4 system-ui,-apple-system,"Segoe UI",sans-serif; }
.card { background:var(--surface); border:1px solid var(--border); border-radius:8px; padding:16px 20px; margin:0 0 20px;
  max-width:1000px; }
h1 { font-size:18px; margin:0 0 2px; } .sub { color:var(--ink2); margin:0 0 12px; }
.tiles { display:flex; gap:28px; flex-wrap:wrap; margin:0 0 8px; }
.tile .k { color:var(--ink2); font-size:12px; } .tile .v { font-size:20px; font-variant-numeric:tabular-nums; }
.chart { width:100%%; height:auto; display:block; font-variant-numeric:tabular-nums; }
.grid { stroke:var(--grid); stroke-width:1; } .axis { stroke:var(--axis); stroke-width:1; }
.tick { fill:var(--ink2); font-size:12px; } .axis-title { fill:var(--ink2); font-size:12px; }
.ref { stroke:var(--ink2); stroke-width:1; stroke-dasharray:4 4; } .ref-label { fill:var(--ink2); font-size:12px; }
.series { fill:none; stroke:var(--series); stroke-width:1.5; stroke-linejoin:round; }
.cross { stroke:var(--ink2); stroke-width:1; } .hover circle { fill:var(--series); stroke:var(--surface); stroke-width:2; }
.hit { fill:transparent; cursor:crosshair; }
.tip { position:fixed; pointer-events:none; background:var(--surface); color:var(--ink); border:1px solid var(--border);
  border-radius:6px; padding:6px 8px; font-size:12px; box-shadow:0 2px 8px rgba(0,0,0,.15); display:none;
  font-variant-numeric:tabular-nums; }
details { margin-top:8px; color:var(--ink2); } a { color:var(--series); }
</style></head><body>
%(cards)s
<div class="tip" id="tip"></div>
<script>
const DATA = %(data)s;
const tip = document.getElementById('tip');
document.querySelectorAll('svg.chart').forEach(svg => {
  const d = DATA[+svg.dataset.index], hit = svg.querySelector('.hit'), g = svg.querySelector('.hover');
  const x0 = +hit.dataset.x0, x1 = +hit.dataset.x1, y1 = +hit.dataset.y1;
  const L = +hit.getAttribute('x'), T = +hit.getAttribute('y'), W = +hit.getAttribute('width'), H = +hit.getAttribute('height');
  hit.addEventListener('mousemove', ev => {
    const p = svg.createSVGPoint(); p.x = ev.clientX; p.y = ev.clientY;
    const q = p.matrixTransform(svg.getScreenCTM().inverse());
    const tx = x0 + (q.x - L) / W * (x1 - x0);
    let lo = 0, hi = d.t.length - 1;
    while (hi - lo > 1) { const m = (lo + hi) >> 1; if (d.t[m] < tx) lo = m; else hi = m; }
    const i = Math.abs(d.t[lo] - tx) <= Math.abs(d.t[hi] - tx) ? lo : hi;
    const cx = L + (d.t[i] - x0) / (x1 - x0) * W, cy = T + H - d.ma[i] / y1 * H;
    g.setAttribute('visibility', 'visible');
    g.querySelector('line').setAttribute('x1', cx); g.querySelector('line').setAttribute('x2', cx);
    g.querySelector('circle').setAttribute('cx', cx); g.querySelector('circle').setAttribute('cy', cy);
    tip.style.display = 'block';
    tip.innerHTML = d.t[i].toFixed(3) + ' ms<br><b>' + d.ma[i] + ' mA</b> (' + d.mv[i] + ' mV, raw ' + d.raw[i] + ')';
    tip.style.left = (ev.clientX + 14) + 'px'; tip.style.top = (ev.clientY + 14) + 'px';
  });
  hit.addEventListener('mouseleave', () => { g.setAttribute('visibility', 'hidden'); tip.style.display = 'none'; });
});
</script></body></html>
"""


def card(trace, index):
    lo, mean, hi = trace.stats()
    info = trace.info
    sub = ["%d samples" % len(trace.samples), "%.0f Hz" % trace.rate_hz(),
           "%.3f ms" % (trace.samples[-1][0] / 1000.0)]
    if "rsense" in info:
        sub.append("R_SENSE %s Ohm" % info["rsense"])
    if "kilis" in info:
        sub.append("kILIS %s" % info["kilis"])
    if "stop" in info:
        sub.append("stop: %s" % info["stop"])
    if info.get("adc_overruns", "0") != "0":
        sub.append("ADC overruns repeated: %s" % info["adc_overruns"])
    if info.get("end") == "aborted":
        sub.append("output aborted (incomplete)")
    tiles = "".join('<div class="tile"><div class="k">%s</div><div class="v">%s</div></div>' % (k, v) for k, v in
                    (("min", "%d mA" % lo), ("mean", "%.0f mA" % mean), ("max", "%d mA" % hi)))
    csv = "t_us,raw,mv,ma\n" + "\n".join(",".join(str(v) for v in s) for s in trace.samples) + "\n"
    href = "data:text/csv;charset=utf-8," + "".join(c if c.isalnum() or c in ",.-" else "%%%02X" % ord(c) for c in csv)
    return ('<div class="card"><h1>Current %s</h1><p class="sub">%s</p><div class="tiles">%s</div>%s'
            '<details><summary>Data</summary><a download="trace_ch%d.csv" href="%s">Download CSV</a> '
            '(%d rows: t_us, raw, mV, mA)</details></div>'
            % (html.escape(trace.title()), html.escape(" · ".join(sub)), tiles, svg_chart(trace, index),
               trace.channel, href, len(trace.samples)))


def write_html(traces, path):
    data = [{"t": trace.t_ms, "ma": trace.ma, "mv": [s[2] for s in trace.samples],
             "raw": [s[1] for s in trace.samples]} for trace in traces]
    title = "Current trace " + ", ".join(t.title() for t in traces)
    page = PAGE % {"title": html.escape(title), "cards": "\n".join(card(t, i) for i, t in enumerate(traces)),
                   "data": json.dumps(data, separators=(",", ":"))}
    with open(path, "w", encoding="utf-8") as f:
        f.write(page)
    return path


def show_mpl(traces):
    import matplotlib.pyplot as plt  # optional dependency
    fig, axes = plt.subplots(len(traces), 1, squeeze=False, figsize=(10, 3.6 * len(traces)))
    for ax, trace in zip(axes[:, 0], traces):
        lo, mean, hi = trace.stats()
        ax.plot(trace.t_ms, trace.ma, lw=1)
        ax.axhline(mean, ls="--", lw=0.8, color="gray")
        ax.set_title("Current %s: min %d / mean %.0f / max %d mA, %.0f Hz"
                     % (trace.title(), lo, mean, hi, trace.rate_hz()))
        ax.set_xlabel("Time (ms)")
        ax.set_ylabel("Current (mA)")
        ax.set_ylim(bottom=0)
        ax.grid(True, alpha=0.3)
    fig.tight_layout()
    plt.show()


# ------------------------------------------------------------------ self test

def synthetic(freq_hz=1000, duty=0.3, peak_ma=2500, rate_hz=37000, ms=100):
    """Terminal text with a synthetic PWM current (like the firmware prints it, with noise lines)."""
    rsense, kilis = 1500, 3700
    lines = ["> trace 1", "Trace CH1 (IS_A) %d ms, as fast as possible ..." % ms,
             "# trace CH1 IS_A samples=%d duration_us=%d rate_hz=%d rsense=%d kilis=%d"
             % (int(ms * rate_hz / 1000), ms * 1000, rate_hz, rsense, kilis),
             "# stop=duration adc_overruns=0 ('q' aborts the output)", "t_us,raw,mv,ma"]
    n = int(ms * rate_hz / 1000)
    for i in range(n):
        t = int(i * 1e6 / rate_hz)
        phase = (t * freq_hz / 1e6) % 1.0
        ma = peak_ma * (1 - math.exp(-phase / 0.02)) if phase < duty else peak_ma * math.exp(-(phase - duty) / 0.01)
        mv = ma * rsense / kilis
        raw = min(4095, int(round(mv * 4095 / 3300)))
        mv = raw * 3300 // 4095
        lines.append("%d,%d,%d,%d" % (t, raw, mv, mv * kilis // rsense))
    lines += ["# end", "Trace CH1: ... samples", "[12.345] CH1 ON 30.00 %"]
    return "\n".join(lines) + "\n"


def selftest(open_browser):
    text = synthetic()
    traces = parse(text)
    assert len(traces) == 1, traces
    tr = traces[0]
    assert tr.channel == 1 and tr.bts == "A" and tr.info["rsense"] == "1500"
    assert len(tr.samples) == 3700, len(tr.samples)
    lo, mean, hi = tr.stats()
    assert lo >= 0 and 0 < mean < hi <= 2500, (lo, mean, hi)
    assert abs(tr.rate_hz() - 37000) < 50, tr.rate_hz()
    # headerless CSV and two blocks in one text
    assert len(parse("0,1,2,3\n10,4,5,6\n")) == 1
    assert len(parse(text + text)) == 2
    assert nice_ticks(0, 100.0)[-1] >= 100 and nice_ticks(0, 7)[0] == 0
    path = os.path.join(tempfile.gettempdir(), "plot_trace_selftest.html")
    write_html(traces, path)
    content = open(path, encoding="utf-8").read()
    assert "<polyline" in content and "Current CH1 (IS_A)" in content and "min" in content
    print("selftest ok: %d samples, min %d / mean %.0f / max %d mA, %s" % (len(tr.samples), lo, mean, hi, path))
    if open_browser:
        webbrowser.open("file:///" + os.path.abspath(path).replace("\\", "/"))
    return 0


# ------------------------------------------------------------------ main

def main(argv=None):
    ap = argparse.ArgumentParser(description="Plot a 'trace' recording of the LED dimmer debug UART "
                                             "(file, stdin or clipboard) as HTML/SVG.")
    ap.add_argument("file", nargs="?", help="text with the trace output ('-' = stdin; default: stdin if redirected, "
                                            "else clipboard)")
    ap.add_argument("-o", "--output", help="HTML file (default: next to the input file, else in %%TEMP%%)")
    ap.add_argument("--no-open", action="store_true", help="do not open the browser")
    ap.add_argument("--mpl", action="store_true", help="show a matplotlib window instead (if matplotlib is installed)")
    ap.add_argument("--selftest", action="store_true", help="parse synthetic PWM data and write a test HTML page")
    args = ap.parse_args(argv)

    if args.selftest:
        return selftest(not args.no_open)

    if args.file and args.file != "-":
        with open(args.file, encoding="utf-8", errors="replace") as f:
            text = f.read()
        source = args.file
    elif args.file == "-" or not sys.stdin.isatty():
        text, source = sys.stdin.read(), None
    else:
        text, source = read_clipboard(), None
        if not text:
            print("No input: clipboard empty or not readable. Give a file or pipe the text in.", file=sys.stderr)
            return 2
    traces = parse(text)
    if not traces:
        print("No trace data found (expected lines 't_us,raw,mv,ma' from the 'trace' command).", file=sys.stderr)
        return 1
    for tr in traces:
        lo, mean, hi = tr.stats()
        print("%s: %d samples, %.0f Hz, min %d / mean %.0f / max %d mA"
              % (tr.title(), len(tr.samples), tr.rate_hz(), lo, mean, hi))

    if args.mpl:
        try:
            show_mpl(traces)
            return 0
        except ImportError:
            print("matplotlib not available, writing HTML instead", file=sys.stderr)

    if args.output:
        path = args.output
    elif source:
        path = os.path.splitext(source)[0] + ".html"
    else:
        path = os.path.join(tempfile.gettempdir(),
                            "trace_%s.html" % datetime.datetime.now().strftime("%Y%m%d_%H%M%S"))
    write_html(traces, path)
    print("written:", path)
    if not args.no_open:
        webbrowser.open("file:///" + os.path.abspath(path).replace("\\", "/"))
    return 0


if __name__ == "__main__":
    sys.exit(main())
