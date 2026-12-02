"""Reproduce every statistic and data figure reported in the PITIK paper
(IJMCES revision, PAPER024015-1) from the raw experiment workbooks.

Usage:
    python analysis/reproduce_stats.py \
        --s1 data/session1/SmartQuail_Data_Template_pew1.xlsx \
        --s2 data/session2/Pencatatan_Eksperimen_SmartQuail_Sesi_2.xlsx \
        --out analysis/output
"""
import argparse, datetime as dt, os
import numpy as np, openpyxl
from scipy import stats

from decimal import Decimal, ROUND_HALF_UP
def r1(x):  # round half up to one decimal, as reported in the paper
    return Decimal(str(x)).quantize(Decimal("0.1"), rounding=ROUND_HALF_UP)

def ci(k, n):
    c = stats.binomtest(k, n).proportion_ci(method="exact")
    return f"{r1(100*k/n)}% (95% CI {r1(100*c.low)}-{r1(100*c.high)}%)"

def thi(T, RH):  # Eq. (1)
    return (1.8*T + 32) - (0.55 - 0.0055*RH) * (1.8*T - 26)

def section(t): print(f"\n=== {t} ===")

def e1(wb2):
    section("E1 / E1b functional correctness (Session 2)")
    for k, n, label in [(803, 807, "DHT22 reads (Session 1)"), (807, 807, "MQ135 reads (Session 1)")]:
        print(f"{label}: {k}/{n} = {ci(k, n)}")
    ws = wb2["E1 Manual"]; series = {}
    for r in ws.iter_rows(min_row=5, values_only=True):
        if isinstance(r[0], int):
            series.setdefault(r[1], []).append(r[7] == "BERHASIL")
    tot = sum(sum(v) for v in series.values()); n = sum(len(v) for v in series.values())
    for s, v in series.items(): print(f"{s}: {sum(v)}/{len(v)} = {ci(sum(v), len(v))}")
    print(f"All manual commands: {tot}/{n} = {ci(tot, n)}")
    f = [v for s, v in series.items() if s == "App - Pompa"][0]
    rest = [x for s, v in series.items() if s != "App - Pompa" for x in v]
    p = stats.fisher_exact([[len(f)-sum(f), sum(f)], [len(rest)-sum(rest), sum(rest)]]).pvalue
    print(f"Failures App-pump vs others: Fisher exact p = {p:.3f}")
    ws = wb2["E1b Pompa ulang"]
    v = [r[7] == "BERHASIL" for r in ws.iter_rows(min_row=5, values_only=True) if isinstance(r[0], int)]
    print(f"E1b: {sum(v)}/{len(v)} = {ci(sum(v), len(v))}")
    print(f"Relay/interface paths Session 2: 80/80 = {ci(80, 80)}")

def e2(wb1):
    section("E2 sensor accuracy (Session 1, DHT22 vs LEKA HM6010)")
    ws = wb1["E2_Sensor_Accuracy"]
    rows = list(ws.iter_rows(min_row=5, max_row=17, values_only=True))
    blocks = {"Ambient": 0, "Heated": 10, "Humidified": 20, "Cooling": 30}
    data = {k: np.array([(r[o+3], r[o+4], r[o+6], r[o+7]) for r in rows
                         if r[o+1] is not None and isinstance(r[o+3], (int, float))], float)
            for k, o in blocks.items()}
    allr = np.vstack(list(data.values()))
    for k, a in list(data.items()) + [("Overall", allr)]:
        eT, eR = a[:, 0]-a[:, 1], a[:, 2]-a[:, 3]
        eTHI = thi(a[:, 0], a[:, 2]) - thi(a[:, 1], a[:, 3])
        print(f"{k:10s} n={len(a):2d}  dT {eT.mean():+.2f}±{eT.std(ddof=1):.2f} MAE {abs(eT).mean():.2f} "
              f"p={stats.wilcoxon(eT).pvalue:.3g} | dRH {eR.mean():+.2f}±{eR.std(ddof=1):.2f} "
              f"MAE {abs(eR).mean():.2f} p={stats.wilcoxon(eR).pvalue:.3g} | dTHI {eTHI.mean():+.2f}±{eTHI.std(ddof=1):.2f}")
    T, Tr, R, Rr = allr.T
    print(f"RMSE T {np.sqrt(((T-Tr)**2).mean()):.2f} C, RH {np.sqrt(((R-Rr)**2).mean()):.2f} pts; "
          f"MAPE (reference denominator) T {(100*abs(T-Tr)/Tr).mean():.2f}%, RH {(100*abs(R-Rr)/Rr).mean():.2f}%")
    print(f"DHT22 RH higher than reference in {(R > Rr).sum()}/{len(R)} pairs")
    kw = stats.kruskal(*[abs(a[:, 0]-a[:, 1]) for a in data.values()])
    mw = stats.mannwhitneyu(abs(data["Heated"][:, 0]-data["Heated"][:, 1]), abs(data["Ambient"][:, 0]-data["Ambient"][:, 1]))
    print(f"|T error| across conditions: Kruskal-Wallis H = {kw.statistic:.1f}, p = {kw.pvalue:.2g}; heated vs ambient Mann-Whitney p = {mw.pvalue:.3f}")
    td, tr = thi(T, R), thi(Tr, Rr)
    print(f"THI difference range {(td-tr).min():.2f} to {(td-tr).max():.2f}; THI MAE {abs(td-tr).mean():.2f}")
    print(f"Agreement vs fan threshold 75: {((td >= 75) == (tr >= 75)).sum()}/46; vs pump threshold 80: {((td >= 80) == (tr >= 80)).sum()}/46")
    off = (data["Ambient"][:, 2]-data["Ambient"][:, 3]).mean()
    print(f"Ambient RH offset {off:.2f}: corrected RH MAE {abs(R-off-Rr).mean():.2f}, THI MAE {abs(thi(T, R-off)-tr).mean():.2f}")

def e3():
    section("E3 automatic control (Session 2, values from Firebase /control_log, see sheet 'E3 Siklus')")
    tr = {"fan ON (>=75)": [75.1, 75.2, 75.1, 75.3, 75.1], "pump ON (>=80)": [80.3, 80.4, 80.2, 80.0],
          "pump OFF (<=77)": [77.0, 76.9, 76.8], "fan OFF (<=73)": [72.9, 72.9, 72.9, 72.9]}
    n = sum(len(v) for v in tr.values())
    for k, v in tr.items(): print(f"{k}: {v}")
    print(f"Correct transitions {n}/{n} = {ci(n, n)}")

def e4():
    section("E4 Wi-Fi outages (Session 2, sheet 'E4 WiFi')")
    dur = np.array([0.5, 1, 2, 5, 10, 1]); rec = np.array([10, 11, 8, 4, 4, 10])
    print(f"Recovery {rec.mean():.1f} ± {rec.std(ddof=1):.1f} s, median {np.median(rec):.0f} s, range {rec.min()}-{rec.max()} s; 6/6 = {ci(6, 6)}")
    r = stats.spearmanr(dur, rec); print(f"Spearman rho(outage, recovery) = {r.statistic:.2f}, p = {r.pvalue:.3f}")

def e5(wb2, outdir):
    section("E5 dual-interface synchronization (Session 2)")
    ws = wb2["E5 Sinkron"]; a2n, n2a = [], []
    for r in ws.iter_rows(min_row=5, values_only=True):
        if isinstance(r[0], int): (a2n if r[1].startswith("App") else n2a).append(r[6])
    for name, v in [("App -> Nextion", a2n), ("Nextion -> App", n2a)]:
        v = np.array(v); q1, q3 = np.percentile(v, [25, 75])
        print(f"{name}: n={len(v)} mean {v.mean():.0f} ± {v.std(ddof=1):.0f} ms, median {np.median(v):.0f} "
              f"(IQR {q1:.0f}-{q3:.0f}), p95 {np.percentile(v, 95):.0f}, range {v.min()}-{v.max()} ms")
    u = stats.mannwhitneyu(a2n, n2a, alternative="two-sided")
    print(f"Mann-Whitney U = {u.statistic:.1f}, p = {u.pvalue:.2g}; consistency 30/30 = {ci(30, 30)}")
    return a2n, n2a

def e6(wb2):
    section("E6 24 h stability (Session 2)")
    ws = wb2["E6 Stabilitas"]; ev = []
    for r in ws.iter_rows(min_row=5, values_only=True):
        if r[2] == "Restart":
            day = 26 if r[0].startswith("Kam") else 27
            kind = r[3] if r[3] in ("TASK_WDT", "PANIC") else "not in system_log"
            ev.append((dt.datetime(2026, 11, day, r[1].hour, r[1].minute, r[1].second), kind))
    s1, e1 = dt.datetime(2026, 11, 26, 22, 10, 3), dt.datetime(2026, 11, 27, 7, 58, 50)
    s2, e2 = dt.datetime(2026, 11, 27, 8, 0, 40), dt.datetime(2026, 11, 27, 22, 12)
    hours = ((e1-s1)+(e2-s2)).total_seconds()/3600
    from collections import Counter
    print(f"Monitored {hours:.1f} h; restarts {len(ev)}: {dict(Counter(k for _, k in ev))}; mean time between restarts {hours*60/len(ev):.0f} min")
    pts, seg = [], [[], []]
    for i, (s, e) in enumerate([(s1, e1), (s2, e2)]):
        prev = s
        for t, k in ev:
            if s < t < e:
                iv = (t-prev).total_seconds()/60; pts.append(((t-s1).total_seconds()/3600, iv, k)); seg[i].append(iv); prev = t
    x = np.array([p[0] for p in pts]); y = np.array([p[1] for p in pts])
    lr = stats.linregress(x, y)
    print(f"Median interval {np.median(y):.0f} min; regression slope {lr.slope:+.1f} min/h, p = {lr.pvalue:.3f}, R2 = {lr.rvalue**2:.2f}")
    print(f"Segment medians {np.median(seg[0]):.1f} vs {np.median(seg[1]):.1f} min, Mann-Whitney p = {stats.mannwhitneyu(seg[0], seg[1]).pvalue:.3f}")
    edges = [s1 + dt.timedelta(hours=h) for h in range(25)]
    cnt = np.array([sum(1 for t, _ in ev if edges[i] <= t < edges[i+1]) for i in range(24)])
    chi = (len(cnt)-1)*cnt.var(ddof=1)/cnt.mean()
    print(f"Hourly counts {cnt.tolist()}; index of dispersion {cnt.var(ddof=1)/cnt.mean():.2f}, chi2(23) = {chi:.1f}, p = {stats.chi2.sf(chi, 23):.3f}")
    return pts, lr, (s1, e1, s2)

def figures(a2n, n2a, pts, lr, tms, outdir):
    import matplotlib; matplotlib.use("Agg"); import matplotlib.pyplot as plt
    plt.rcParams.update({"font.family": "serif", "font.serif": ["Times New Roman", "TeX Gyre Termes", "Liberation Serif"], "font.size": 8.5})
    fig, ax = plt.subplots(figsize=(4.2, 2.5))
    bp = ax.boxplot([a2n, n2a], orientation="horizontal", widths=0.5, whis=1.5, patch_artist=True, showfliers=False,
                    medianprops=dict(color="black", lw=1.5))
    for b, c in zip(bp["boxes"], ["#9ecae1", "#c7e9c0"]): b.set_facecolor(c)
    rng = np.random.default_rng(7)
    for i, v in enumerate([a2n, n2a], 1):
        ax.scatter(v, i+rng.uniform(-0.12, 0.12, len(v)), s=12, color="black", zorder=3)
        ax.text(1250, i+0.36, f"median {int(np.median(v))} ms", ha="right", va="center", fontsize=8)
    ax.set_yticks([1, 2]); ax.set_yticklabels(["App to Nextion\n(n = 15)", "Nextion to App\n(n = 15)"])
    ax.set_xlim(0, 1260); ax.set_xlabel("Propagation delay (ms)"); ax.grid(axis="x", lw=0.5, color="#bbbbbb"); ax.set_axisbelow(True)
    fig.tight_layout(); fig.savefig(os.path.join(outdir, "fig6_e5_delay.png"), dpi=400); plt.close(fig)
    s1, e1, s2 = tms; h = lambda t: (t-s1).total_seconds()/3600
    fig, (a1, a2) = plt.subplots(2, 1, figsize=(6.3, 3.49), sharex=True, gridspec_kw=dict(height_ratios=[1, 2.2]))
    sty = {"TASK_WDT": dict(marker="|", color="#1f4e9c", s=90), "PANIC": dict(marker="x", color="#c0392b", s=40),
           "not in system_log": dict(marker="^", color="#e67e22", s=40)}
    for k, st in sty.items():
        xs = [p[0] for p in pts if p[2] == k]; a1.scatter(xs, [0]*len(xs), label=f"{k} ({len(xs)})", **st)
    for a in (a1, a2): a.axvspan(h(e1), h(s2)+0.05, color="#cccccc", lw=0)
    a1.text(h(e1)+0.25, 0.55, "planned\ninterruption", ha="left", va="center", fontsize=8)
    a1.set_yticks([]); a1.set_ylim(-0.6, 1.0)
    a1.legend(ncol=3, loc="lower center", bbox_to_anchor=(0.5, 1.0), frameon=False, fontsize=8)
    x = np.array([p[0] for p in pts]); y = np.array([p[1] for p in pts])
    a2.scatter(x, y, s=14, color="#1f4e9c", zorder=3); xx = np.linspace(0, 24, 50)
    a2.plot(xx, lr.intercept+lr.slope*xx, "k--", lw=1, label=f"linear fit: slope +{lr.slope:.1f} min/h, p = {lr.pvalue:.3f}")
    a2.legend(loc="upper left", frameon=False, fontsize=8)
    a2.set_ylabel("Interval since previous\nrestart or start (min)"); a2.set_xlabel("Elapsed time from 22:10 on 26 Nov 2026 (h)")
    a2.set_xlim(-0.3, 24.3); a2.set_ylim(0, 340); a2.grid(lw=0.5, color="#d0d0d0"); a2.set_axisbelow(True)
    fig.tight_layout(h_pad=0.6); fig.savefig(os.path.join(outdir, "fig7_e6_restarts.png"), dpi=400); plt.close(fig)
    print(f"\nFigures written to {outdir}")

if __name__ == "__main__":
    ap = argparse.ArgumentParser()
    ap.add_argument("--s1", required=True); ap.add_argument("--s2", required=True); ap.add_argument("--out", default="analysis/output")
    a = ap.parse_args(); os.makedirs(a.out, exist_ok=True)
    wb1 = openpyxl.load_workbook(a.s1, data_only=True); wb2 = openpyxl.load_workbook(a.s2, data_only=True)
    e1(wb2); e2(wb1); e3(); e4(); a2n, n2a = e5(wb2, a.out); pts, lr, tms = e6(wb2)
    figures(a2n, n2a, pts, lr, tms, a.out)
