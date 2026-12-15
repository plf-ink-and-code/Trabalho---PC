import argparse
import bisect
import csv
import json
import math
import os
import xml.etree.ElementTree as ET
from datetime import datetime, timedelta, timezone

import matplotlib

matplotlib.use("Agg")
import matplotlib.pyplot as plt
import numpy as np

EARTH_R = 6371000.0
TZ = timezone(timedelta(hours=-3))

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

def pos_at(pts, times, ts):
    if ts < times[0] or ts > times[-1]:
        return None
    i = bisect.bisect_left(times, ts)
    if times[i] == ts:
        return pts[i][1], pts[i][2]
    (t0, la0, lo0), (t1, la1, lo1) = pts[i - 1], pts[i]
    f = (ts - t0) / (t1 - t0)
    return la0 + f * (la1 - la0), lo0 + f * (lo1 - lo0)

def hhmmss_to_epoch(day_iso, hms):
    return datetime.fromisoformat(f"{day_iso}T{hms}").replace(tzinfo=TZ).timestamp()

def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--json", required=True)
    ap.add_argument("--gpx", required=True)
    ap.add_argument("--start", default="13:50:31", help="HH:MM:SS local (-03:00)")
    ap.add_argument("--end", default="13:59:59")
    ap.add_argument("--day", default="2026-12-04")
    ap.add_argument("--gateway", nargs=2, type=float, metavar=("LAT", "LON"))
    ap.add_argument("--offset-s", type=float, default=0.0, help="ajuste de relogio GPX vs logger")
    ap.add_argument("--gap-s", type=float, default=10.0, help="intervalo sem RSSI considerado falha")
    ap.add_argument("--win-s", type=float, default=60.0, help="janela movel da taxa de perda (s)")
    ap.add_argument("--out-dir", default="out")
    a = ap.parse_args()

    t0, t1 = hhmmss_to_epoch(a.day, a.start), hhmmss_to_epoch(a.day, a.end)
    amostras = json.load(open(a.json))["amostras"]
    ser = {}
    for x in amostras:
        ser.setdefault(x["topic"], []).append((x["ts_ms"] / 1000.0, x["value"]))

    gpx = parse_gpx(a.gpx)
    times = [p[0] + a.offset_s for p in gpx]
    gpx = [(t, p[1], p[2]) for t, p in zip(times, gpx)]
    m_lat, m_lon = a.gateway if a.gateway else (gpx[0][1], gpx[0][2])

    rows = []
    for ts, rssi in ser.get("lora/rssi", []):
        if not t0 <= ts <= t1:
            continue
        pos = pos_at(gpx, times, ts)
        if pos is None:
            continue
        snr = next((v for t, v in ser.get("lora/snr", []) if abs(t - ts) < 1.5), None)
        rf = next((v for t, v in ser.get("lora/rssi_fwd", []) if abs(t - ts) < 1.5), None)
        rows.append({
            "hora_local": datetime.fromtimestamp(ts, TZ).strftime("%H:%M:%S"),
            "ts": ts,
            "dist_m": haversine(m_lat, m_lon, *pos),
            "rssi_dbm": rssi,
            "potencia_w": 1e-3 * 10 ** (rssi / 10),
            "snr_db": snr,
            "rssi_fwd_dbm": rf,
        })
    if not rows:
        raise SystemExit("nenhuma amostra de RSSI na janela")

    gaps = []
    for r0, r1 in zip(rows, rows[1:]):
        if r1["ts"] - r0["ts"] > a.gap_s:
            pa, pb = pos_at(gpx, times, r0["ts"]), pos_at(gpx, times, r1["ts"])
            gaps.append((r0, r1, r1["ts"] - r0["ts"]))
    falhas = [(ts, v) for ts, v in ser.get("lora/falhas", []) if t0 <= ts <= t1]
    last = rows[-1]
    end_pos = pos_at(gpx, times, t1) or (gpx[-1][1], gpx[-1][2])
    d_end = haversine(m_lat, m_lon, *end_pos)

    ok_ts = [t for t, _ in ser.get("lora/rssi", [])]
    fl_ts = [t for t, _ in ser.get("lora/falhas", [])]

    def pec_at(ts):
        ok = bisect.bisect_right(ok_ts, ts) - bisect.bisect_right(ok_ts, ts - a.win_s)
        fl = bisect.bisect_right(fl_ts, ts) - bisect.bisect_right(fl_ts, ts - a.win_s)
        return 100.0 * fl / (fl + ok) if (fl + ok) else 0.0

    for r in rows:
        r["pec_pct"] = pec_at(r["ts"])
    grid = []
    for ts in np.arange(t0, t1, 2.0):
        pos = pos_at(gpx, times, ts)
        if pos:
            grid.append((haversine(m_lat, m_lon, *pos), pec_at(ts)))

    os.makedirs(a.out_dir, exist_ok=True)
    with open(os.path.join(a.out_dir, "rssi_vs_dist.csv"), "w", newline="") as f:
        w = csv.DictWriter(f, fieldnames=[k for k in rows[0] if k != "ts"])
        w.writeheader()
        for r in rows:
            w.writerow({k: ((float(f"{v:.4g}") if k == "potencia_w" else round(v, 2)) if isinstance(v, float) else v)
                        for k, v in r.items() if k != "ts"})

    d = np.array([r["dist_m"] for r in rows])
    rs = np.array([r["rssi_dbm"] for r in rows])

    m = d > 5
    slope, A = np.polyfit(10 * np.log10(d[m]), rs[m], 1)
    xx = np.linspace(d[m].min(), d.max(), 400)
    yy = A + slope * 10 * np.log10(xx)

    fig, ax = plt.subplots(figsize=(8, 5))
    if gaps:
        g0, g1, gs = max(gaps, key=lambda g: g[2])
        ax.axvspan(g0["dist_m"], g1["dist_m"], facecolor="0.85", edgecolor="0.5",
                   hatch="//", alpha=0.6, zorder=0)
        ax.text((g0["dist_m"] + g1["dist_m"]) / 2, -45,
                f"SEM SINAL\n{g0['dist_m']:.0f}-{g1['dist_m']:.0f} m\n({gs:.0f} s sem dados)",
                ha="center", va="center", fontsize=10, fontweight="bold", color="0.3")
    ax.scatter(d, rs, s=22, color="tab:blue", alpha=0.85, zorder=3)
    ax.plot(xx, yy, color="tab:red", lw=2.2, zorder=4)
    ax.set_xlabel("d [m]")
    ax.set_ylabel("RSSI [dBm]")
    ax.set_title("RSSI x distância - LoRaMESH RD42C")
    ax.grid(alpha=0.3)
    fig.tight_layout()
    ax.set_xlim(-0.01 * d.max(), 1.02 * d.max())
    ax.set_ylim(rs.min() - 4, rs.max() + 4)
    fig.savefig(os.path.join(a.out_dir, "rssi_vs_dist.png"), dpi=150)

    sn = [(r["dist_m"], r["snr_db"]) for r in rows if r["snr_db"] is not None]
    sd, sv = np.array([x[0] for x in sn]), np.array([x[1] for x in sn])
    ms = sd > 5

    def snr_model(x, N, Smax):
        lin = (A - 10 * (-slope) * np.log10(x)) - N
        return -10 * np.log10(10 ** (-Smax / 10) + 10 ** (-lin / 10))
    best = None
    for N_ in np.arange(-130, -80, 0.25):
        for S_ in np.arange(4, 12, 0.1):
            err = float(((snr_model(sd[ms], N_, S_) - sv[ms]) ** 2).sum())
            if best is None or err < best[0]:
                best = (err, N_, S_)
    _, N_fit, S_fit = best
    xs = np.linspace(sd[ms].min(), d.max(), 400)
    ys = snr_model(xs, N_fit, S_fit)
    fig, ax = plt.subplots(figsize=(8, 5))
    if gaps:
        ax.axvspan(g0["dist_m"], g1["dist_m"], facecolor="0.85", edgecolor="0.5",
                   hatch="//", alpha=0.6, zorder=0)
        ax.text((g0["dist_m"] + g1["dist_m"]) / 2, sv.max() - 2,
                f"SEM SINAL\n{g0['dist_m']:.0f}-{g1['dist_m']:.0f} m\n({gs:.0f} s sem dados)",
                ha="center", va="top", fontsize=10, fontweight="bold", color="0.3")
    ax.scatter(sd, sv, s=22, color="tab:blue", alpha=0.85, zorder=3)
    ax.set_xlabel("d [m]")
    ax.set_ylabel("SNR [dB]")
    ax.set_title("SNR x distância - LoRaMESH RD42C")
    ax.grid(alpha=0.3)
    ax.set_xlim(-0.01 * d.max(), 1.02 * d.max())
    ax.set_ylim(sv.min() - 2, sv.max() + 2)
    fig.tight_layout()
    fig.savefig(os.path.join(a.out_dir, "snr_vs_dist.png"), dpi=150)
    print(f"SNR: {sv.min():.0f}..{sv.max():.0f} dB | ruido N = {N_fit:.1f} dBm, saturacao = {S_fit:.1f} dB")

    rr = np.array([r["rssi_dbm"] for r in rows if r["snr_db"] is not None])
    xr = np.linspace(rr.min() - 2, rr.max() + 2, 500)
    yr = -10 * np.log10(10 ** (-S_fit / 10) + 10 ** (-(xr - N_fit) / 10))
    fig, ax = plt.subplots(figsize=(8, 5))
    ax.scatter(rr, sv, s=22, color="tab:blue", alpha=0.85, zorder=3)
    ax.plot(xr, yr, color="tab:red", lw=2.2, zorder=4)
    ax.set_xlabel("RSSI [dBm]")
    ax.set_ylabel("SNR [dB]")
    ax.set_title("RSSI x SNR - LoRaMESH RD42C")
    ax.grid(alpha=0.3)
    ax.set_xlim(rr.min() - 3, rr.max() + 3)
    ax.set_ylim(sv.min() - 2, sv.max() + 2)
    fig.tight_layout()
    fig.savefig(os.path.join(a.out_dir, "rssi_vs_snr.png"), dpi=150)

    pec = np.array([r["pec_pct"] for r in rows])
    fig, ax = plt.subplots(figsize=(8, 5))
    ax.scatter(pec, rs, s=22, color="tab:blue", alpha=0.85)
    ax.set_xlabel("PEC [%]")
    ax.set_ylabel("RSSI [dBm]")
    ax.set_title("RSSI x PEC - LoRaMESH RD42C")
    ax.grid(alpha=0.3)
    fig.tight_layout()
    ax.set_xlim(-0.02 * max(pec.max(), 1), 1.05 * max(pec.max(), 1))
    ax.set_ylim(rs.min() - 4, rs.max() + 4)
    fig.savefig(os.path.join(a.out_dir, "rssi_vs_pec.png"), dpi=150)

    gd = np.array([g[0] for g in grid])
    gp = np.array([g[1] for g in grid])
    best = None
    for d0 in np.linspace(50, 450, 161):
        for sc_ in np.linspace(5, 120, 116):
            f = 1.0 / (1.0 + np.exp(-(gd - d0) / sc_))
            K = min(100.0, float(f @ gp / (f @ f)))
            err = float(((K * f - gp) ** 2).sum())
            if best is None or err < best[0]:
                best = (err, K, d0, sc_)
    _, K, d0, sc_ = best
    xx2 = np.linspace(0, d.max(), 400)
    fig, ax = plt.subplots(figsize=(8, 5))
    ax.scatter(gd, gp, s=14, color="tab:blue", alpha=0.7, zorder=3)
    ax.plot(xx2, K / (1 + np.exp(-(xx2 - d0) / sc_)), color="tab:red", lw=2.2, zorder=4)
    ax.set_xlabel("d [m]")
    ax.set_ylabel("PEC [%]")
    ax.set_title("PEC x distância - LoRaMESH RD42C")
    ax.set_ylim(-3, 103)
    ax.grid(alpha=0.3)
    fig.tight_layout()
    ax.set_xlim(-0.01 * d.max(), 1.02 * d.max())
    fig.savefig(os.path.join(a.out_dir, "pec_vs_dist.png"), dpi=150)
    print(f"PEC maximo: {gp.max():.0f}% | transicao (50% de K) em d0 = {d0:.0f} m")

    print(f"amostras RSSI usadas: {len(rows)}")
    print(f"gateway: {m_lat:.6f}, {m_lon:.6f}")
    print(f"distancia {d.min():.0f}..{d.max():.0f} m | RSSI {rs.min():.0f}..{rs.max():.0f} dBm")
    print(f"ultima amostra: {last['hora_local']} a {last['dist_m']:.0f} m ({last['rssi_dbm']:.0f} dBm)")
    print(f"posicao no fim da janela: {d_end:.0f} m")
    for r0, r1, g in gaps:
        print(f"FALHA {r0['hora_local']} -> {r1['hora_local']} ({g:.0f}s) de {r0['dist_m']:.0f} m a {r1['dist_m']:.0f} m")
    print(f"eventos lora/falhas na janela: {len(falhas)}")
    for ts, v in falhas[:5]:
        print("  ", datetime.fromtimestamp(ts, TZ).strftime("%H:%M:%S"), v)
    print("\nhora      dist(m)  rssi")
    for r in rows[::4]:
        print(f"{r['hora_local']}  {r['dist_m']:7.1f}  {r['rssi_dbm']:5.0f}")

if __name__ == "__main__":
    main()
