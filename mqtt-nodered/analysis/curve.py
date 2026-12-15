import argparse
import bisect
import csv
import math
import os
import sqlite3
import xml.etree.ElementTree as ET
from datetime import datetime, timezone

import numpy as np

EARTH_R = 6371000.0

def haversine(lat1, lon1, lat2, lon2):
    p1, p2 = math.radians(lat1), math.radians(lat2)
    dp, dl = p2 - p1, math.radians(lon2 - lon1)
    a = math.sin(dp / 2) ** 2 + math.cos(p1) * math.cos(p2) * math.sin(dl / 2) ** 2
    return 2 * EARTH_R * math.asin(math.sqrt(a))

def parse_gpx(path):
    pts = []
    for el in ET.parse(path).getroot().iter():
        if not el.tag.endswith("trkpt"):
            continue
        t = next((c.text for c in el if c.tag.endswith("time")), None)
        if t is None:
            continue
        ts = datetime.fromisoformat(t.strip().replace("Z", "+00:00")).timestamp()
        pts.append((ts, float(el.get("lat")), float(el.get("lon"))))
    return sorted(pts)

def load_samples(db_path):
    db = sqlite3.connect(f"file:{db_path}?mode=ro", uri=True)
    out = {}
    for ts, topic, val in db.execute(
        "SELECT ts_ms, topic, value FROM samples WHERE topic LIKE 'lora/%' ORDER BY ts_ms"
    ):
        ts_l, v_l = out.setdefault(topic, ([], []))
        ts_l.append(ts / 1000.0)
        v_l.append(val)
    return out

def _after(series, ts, tol=1.0):
    ts_l, v_l = series
    i = bisect.bisect_left(ts_l, ts - 0.05)
    return v_l[i] if i < len(ts_l) and ts_l[i] <= ts + tol else None

class Track:
    def __init__(self, pts, max_gap_s=10.0):
        self.t = np.array([p[0] for p in pts])
        self.lat = np.array([p[1] for p in pts])
        self.lon = np.array([p[2] for p in pts])
        self.max_gap = max_gap_s

    def position(self, ts):
        if len(self.t) == 0 or ts < self.t[0] or ts > self.t[-1]:
            return None
        i = int(np.searchsorted(self.t, ts))
        if i > 0 and self.t[i] - self.t[i - 1] > self.max_gap:
            return None
        return (float(np.interp(ts, self.t, self.lat)), float(np.interp(ts, self.t, self.lon)))

def build_rows(samples, track, gateway, offset_s=0.0):
    rows = []
    snr, rf, sf = (samples.get(k, ([], [])) for k in ("lora/snr", "lora/rssi_fwd", "lora/snr_fwd"))
    for topic, ok in (("lora/rssi", 1), ("lora/falhas", 0)):
        ts_l, v_l = samples.get(topic, ([], []))
        for ts, v in zip(ts_l, v_l):
            pos = track.position(ts + offset_s)
            if pos is None:
                continue
            rows.append({
                "ts": ts, "d_m": haversine(gateway[0], gateway[1], pos[0], pos[1]), "ok": ok,
                "rssi": v if ok else None,
                "snr": _after(snr, ts) if ok else None,
                "rssi_fwd": _after(rf, ts) if ok else None,
                "snr_fwd": _after(sf, ts) if ok else None,
            })
    return sorted(rows, key=lambda r: r["ts"])

def _med(vals):
    vals = [v for v in vals if v is not None]
    return float(np.median(vals)) if vals else None

def bin_stats(rows, width_m):
    bins = {}
    for r in rows:
        bins.setdefault(int(r["d_m"] // width_m), []).append(r)
    out = []
    for k in sorted(bins):
        g = bins[k]
        ok = [r for r in g if r["ok"]]
        out.append({
            "d_lo": k * width_m, "d_hi": (k + 1) * width_m, "n_ok": len(ok), "n_fail": len(g) - len(ok),
            "per_pct": 100.0 * (len(g) - len(ok)) / len(g),
            "rssi_med": _med([r["rssi"] for r in ok]), "snr_med": _med([r["snr"] for r in ok]),
        })
    return out

def fit_log_distance(rows, min_d=5.0):
    pts = [(r["d_m"], r["rssi"]) for r in rows if r["ok"] and r["d_m"] >= min_d]
    if len(pts) < 3:
        return None
    x = np.log10([p[0] for p in pts])
    y = np.array([p[1] for p in pts])
    if np.ptp(x) == 0:
        return None
    slope, a = np.polyfit(x, y, 1)
    r2 = 1 - np.sum((y - (a + slope * x)) ** 2) / np.sum((y - y.mean()) ** 2) if np.ptp(y) else 1.0
    return {"n": float(-slope / 10), "rssi_1m": float(a), "r2": float(r2), "samples": len(pts)}

def write_csv(path, rows, fields):
    with open(path, "w", newline="") as f:
        w = csv.DictWriter(f, fieldnames=fields)
        w.writeheader()
        w.writerows(rows)

def plot(path, rows, bins, fit):
    import matplotlib
    matplotlib.use("Agg")
    import matplotlib.pyplot as plt

    fig, (a1, a2) = plt.subplots(2, 1, figsize=(9, 8), sharex=True)
    ok = [r for r in rows if r["ok"]]
    a1.scatter([r["d_m"] for r in ok], [r["rssi"] for r in ok], s=8, alpha=0.4, label="amostras")
    bm = [b for b in bins if b["rssi_med"] is not None]
    a1.plot([(b["d_lo"] + b["d_hi"]) / 2 for b in bm], [b["rssi_med"] for b in bm], "o-", c="C1", label="mediana/faixa")
    if fit:
        xs = np.logspace(np.log10(max(fit_min(rows), 1)), np.log10(max(r["d_m"] for r in rows)), 50)
        a1.plot(xs, fit["rssi_1m"] - 10 * fit["n"] * np.log10(xs), "k--", label=f"ajuste n={fit['n']:.2f}")
    a1.set_ylabel("RSSI (dBm)")
    a1.legend()
    a1.grid(alpha=0.3)
    a2.bar([(b["d_lo"] + b["d_hi"]) / 2 for b in bins], [b["per_pct"] for b in bins],
           width=[(b["d_hi"] - b["d_lo"]) * 0.9 for b in bins])
    a2.set_ylabel("PER (%)")
    a2.set_xlabel("Distancia (m)")
    a2.set_xscale("log")
    a2.grid(alpha=0.3)
    fig.tight_layout()
    fig.savefig(path, dpi=130)
    plt.close(fig)

def fit_min(rows):
    return min((r["d_m"] for r in rows if r["ok"] and r["d_m"] > 0), default=1.0)

def run(args):
    track = Track(parse_gpx(args.gpx))
    if len(track.t) == 0:
        raise SystemExit("GPX sem pontos com horario")
    gateway = tuple(args.gateway) if args.gateway else (float(track.lat[0]), float(track.lon[0]))
    rows = build_rows(load_samples(args.db), track, gateway, args.offset_s)
    if not rows:
        raise SystemExit("Nenhuma amostra lora/* dentro do horario do GPX (confira relogios e --offset-s)")
    bins = bin_stats(rows, args.bin_m)
    fit = fit_log_distance(rows, args.min_d)
    os.makedirs(args.out_dir, exist_ok=True)
    write_csv(os.path.join(args.out_dir, "merged.csv"), rows, ["ts", "d_m", "ok", "rssi", "snr", "rssi_fwd", "snr_fwd"])
    write_csv(os.path.join(args.out_dir, "bins.csv"), bins,
              ["d_lo", "d_hi", "n_ok", "n_fail", "per_pct", "rssi_med", "snr_med"])
    plot(os.path.join(args.out_dir, "curve.png"), rows, bins, fit)
    print(f"gateway = {gateway[0]:.6f},{gateway[1]:.6f} | consultas = {len(rows)} | dmax = {max(r['d_m'] for r in rows):.0f} m")
    print("ajuste log-distancia:", fit if fit else "dados insuficientes")
    return rows, bins, fit

def main(argv=None):
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument("--db", required=True)
    p.add_argument("--gpx", required=True)
    p.add_argument("--gateway", nargs=2, type=float, metavar=("LAT", "LON"), help="posicao do gateway (padrao: 1o ponto do GPX)")
    p.add_argument("--offset-s", type=float, default=0.0, help="soma ao horario das amostras (relogios desalinhados)")
    p.add_argument("--bin-m", type=float, default=10.0)
    p.add_argument("--min-d", type=float, default=5.0, help="ignora no ajuste distancias menores (erro do GPS)")
    p.add_argument("--out-dir", default="out")
    return run(p.parse_args(argv))

if __name__ == "__main__":
    main()
