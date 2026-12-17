import numpy as np, json, sys
from sklearn.cluster import KMeans
z = np.load('frames.npz'); F = z['frames']; L = z['labels']; meta = z['meta']
maps = np.array([m.rsplit(':', 1)[0] for m in meta]); umaps = sorted(set(maps))
N = len(F); print(N, "frames", F.shape, len(umaps), "maps")
out = {}

def srgb2lab(rgb):                       # rgb uint8 (...,3) -> Lab
    c = rgb.astype(np.float32) / 255
    lin = np.where(c <= 0.04045, c / 12.92, ((c + 0.055) / 1.055) ** 2.4)
    M = np.array([[0.4124564, 0.3575761, 0.1804375], [0.2126729, 0.7151522, 0.0721750], [0.0193339, 0.1191920, 0.9503041]], np.float32)
    xyz = lin @ M.T / np.array([0.95047, 1.0, 1.08883], np.float32)
    f = np.where(xyz > 0.008856, np.cbrt(xyz), 7.787 * xyz + 16 / 116)
    return np.stack([116 * f[..., 1] - 16, 500 * (f[..., 0] - f[..., 1]), 200 * (f[..., 1] - f[..., 2])], -1).astype(np.float32)

rng = np.random.default_rng(0)
pix = F.reshape(-1, 3)
sub = pix[rng.choice(len(pix), 3_000_000, replace=False)]

# ------------------------------------------------ A. SVD of the pixel colours
def svd_report(X, name):
    Xc = X - X.mean(0)
    s_c = np.linalg.svd(Xc, compute_uv=False); _, _, Vt = np.linalg.svd(Xc[:200000], full_matrices=False)
    s_u = np.linalg.svd(X, compute_uv=False)
    var = s_c ** 2 / np.sum(s_c ** 2)
    print(f"\n[{name}] centred singular values {np.round(s_c / np.sqrt(len(X)), 2)}  variance share {np.round(100 * var, 1)} %")
    print(f"[{name}] uncentred share of energy {np.round(100 * s_u ** 2 / np.sum(s_u ** 2), 1)} %")
    for i in range(3): print(f"   PC{i + 1}: {np.round(Vt[i], 2)}")
    return dict(var=var.tolist(), vecs=Vt.tolist(), mean=X.mean(0).tolist())
out['svd_rgb'] = svd_report(sub.astype(np.float32) / 255, "sRGB 0..1")
lab_sub = srgb2lab(sub)
out['svd_lab'] = svd_report(lab_sub, "CIELab")

# ------------------------------------------------ B. SVD of frame x colour histograms (which colours come together)
B = 8
q = (F // (256 // B)).astype(np.int32)
idx = q[..., 0] * B * B + q[..., 1] * B + q[..., 2]
H = np.zeros((N, B ** 3), np.float32)
for i in range(N): H[i] = np.bincount(idx[i].ravel(), minlength=B ** 3)
H /= H.sum(1, keepdims=True)
sU = np.linalg.svd(H, compute_uv=False); Hc = H - H.mean(0); sC = np.linalg.svd(Hc, compute_uv=False)
cumU = np.cumsum(sU ** 2) / np.sum(sU ** 2); cumC = np.cumsum(sC ** 2) / np.sum(sC ** 2)
print("\n[frame x colour histogram, 8x8x8 bins, %d frames]" % N)
print("  uncentred: ranks for 90/95/99 %% of energy:", [int(np.searchsorted(cumU, t) + 1) for t in (.9, .95, .99)])
print("  centred (frame-to-frame variation only): ranks for 50/80/90 %%:", [int(np.searchsorted(cumC, t) + 1) for t in (.5, .8, .9)])
U, S, Vt = np.linalg.svd(Hc, full_matrices=False)
def bin_rgb(b): return np.array([b // (B * B), (b // B) % B, b % B]) * (256 // B) + 256 // (2 * B)
print("  top variation components, the colours that move together (+ / -):")
for k in range(4):
    v = Vt[k]; top = np.argsort(v)[::-1][:3]; bot = np.argsort(v)[:3]
    print(f"   comp {k + 1} ({100 * S[k] ** 2 / np.sum(S ** 2):.1f}% of variation): +", [tuple(bin_rgb(b)) for b in top], " -", [tuple(bin_rgb(b)) for b in bot])
out['hist'] = dict(cumU=cumU[:60].tolist(), cumC=cumC[:60].tolist())
np.save('Vt_hist.npy', Vt[:8])

# ------------------------------------------------ C. palettes: train on some maps, test on others (new levels)
hold = [m for i, m in enumerate(umaps) if i % 3 == 2]                    # 6 maps never seen when the palette is made
tr = ~np.isin(maps, hold); te = ~tr
def hist32(frames):
    qq = (frames // 8).astype(np.int32).reshape(-1, 3)
    h = np.bincount(qq[:, 0] * 1024 + qq[:, 1] * 32 + qq[:, 2], minlength=32768).astype(np.float64)
    cols = (np.stack([np.arange(32768) // 1024, (np.arange(32768) // 32) % 32, np.arange(32768) % 32], 1) * 8 + 4).astype(np.uint8)
    return cols, h
def weighted_kmeans(frames, k, seed=0):
    cols, h = hist32(frames); nz = h > 0
    lab = srgb2lab(cols[nz]); km = KMeans(k, n_init=4, random_state=seed).fit(lab, sample_weight=h[nz])
    c = km.cluster_centers_
    # back to RGB: weighted mean of the member colours (stays inside the real colour range)
    rgb = np.stack([np.average(cols[nz][km.labels_ == j].astype(float), axis=0, weights=h[nz][km.labels_ == j]) for j in range(k)])
    cov = np.array([h[nz][km.labels_ == j].sum() for j in range(k)]) / h.sum()
    return rgb.round().astype(np.uint8), cov
def quantise(frames, pal):
    lp = srgb2lab(pal); X = srgb2lab(frames.reshape(-1, 3)); best = np.empty(len(X), np.int32); err = np.empty(len(X), np.float32)
    for s in range(0, len(X), 400000):
        d = ((X[s:s + 400000, None, :] - lp[None]) ** 2).sum(-1); best[s:s + 400000] = d.argmin(1); err[s:s + 400000] = np.sqrt(d.min(1))
    return best.reshape(frames.shape[:-1]), err
def evaluate(frames, pal):
    _, e = quantise(frames, pal); return float(e.mean()), float(np.percentile(e, 95))
ks = [2, 4, 6, 8, 12, 16, 24, 32]
print("\n[palette size vs error on the held-out maps (mean / 95th percentile colour error, CIELab units; ~2.3 is just noticeable)]")
curve = []
Ftest = F[te][::3]
for k in ks:
    pal, _ = weighted_kmeans(F[tr], k); m, p = evaluate(Ftest, pal); curve.append((k, m, p)); print(f"  k={k:2d}: {m:5.1f} / {p:5.1f}")
out['curve'] = curve
# baselines at 16 colours
grey = np.repeat((np.linspace(0, 255, 16)).astype(np.uint8)[:, None], 3, 1)
cube = np.array([[r, g, b] for r in np.linspace(0, 255, 4) for g in np.linspace(0, 255, 2) for b in np.linspace(0, 255, 2)]).astype(np.uint8)
import re
hdr = open('/mnt/user-data/outputs/firmware/colors.h').read()
cur = np.array([[int(a), int(b), int(c)] for a, b, c in re.findall(r'X\(\w+,\s*(\d+),\s*(\d+),\s*(\d+)\)', hdr)], np.uint8)
pal16_tr, _ = weighted_kmeans(F[tr], 16)
print("\n[16 colours on the held-out maps]")
for name, p in [("k-means from other maps", pal16_tr), ("16 greys", grey), ("fixed RGB grid 4x2x2", cube), ("current placeholder palette", cur)]:
    m, p95 = evaluate(Ftest, p); print(f"  {name:28s}: {m:5.1f} / {p95:5.1f}"); out['base_' + name] = (m, p95)

# final palette from every frame
pal, cov = weighted_kmeans(F, 16)
order = np.argsort(-cov); pal, cov = pal[order], cov[order]
np.save('pal16.npy', pal); np.save('cov16.npy', cov)
print("\n[final 16 colour palette, most used first]")
for i, (c, w) in enumerate(zip(pal, cov)): print(f"  {i:2d} #{c[0]:02X}{c[1]:02X}{c[2]:02X}  {100 * w:5.1f}%")

# ------------------------------------------------ D. what the entities look like
cn = z['class_names'].tolist()
GROUPS = {"enemy: imp": ["DoomImp"], "enemy: zombie/shotgun/chaingun guy": ["Zombieman", "ShotgunGuy", "ChaingunGuy"],
          "enemy: demon/cacodemon": ["Demon", "Cacodemon"], "fireball": ["DoomImpBall"],
          "health: medikit/stimpack": ["Medikit", "Stimpack"], "health bonus/soulsphere": ["HealthBonus", "Soulsphere"],
          "keys (red/blue/yellow card)": ["RedCard", "BlueCard", "YellowCard"], "ammo (clip/shell/rocket + boxes)": ["Clip", "ClipBox", "Shell", "ShellBox", "RocketAmmo", "RocketBox"],
          "armor": ["ArmorBonus", "GreenArmor"], "barrel": ["ExplosiveBarrel"], "blood/dead things": ["Blood", "SmallBloodPool", "DeadDoomImp", "DeadZombieMan", "DeadZombieman", "DeadShotgunGuy", "DeadMarine", "GibbedMarine"]}
print("\n[entities: the pixels the engine marks as that object -> dominant colours (cluster share)]")
gmask = {}
for g, members in GROUPS.items():
    ids = [cn.index(m) for m in members if m in cn]
    mask = np.isin(L, ids); n = int(mask.sum()); gmask[g] = mask
    if n < 300: print(f"  {g:36s} only {n} px, skipped"); continue
    px = F[mask]; k = 4 if n > 2000 else 3
    km = KMeans(k, n_init=3, random_state=0).fit(srgb2lab(px)); cnt = np.bincount(km.labels_, minlength=k); o = np.argsort(-cnt)
    cols = [px[km.labels_ == j].mean(0).round().astype(int) for j in o]
    print(f"  {g:36s} {n:6d} px  " + "  ".join(f"#{c[0]:02X}{c[1]:02X}{c[2]:02X} {round(100 * cnt[j] / n)}%" for c, j in zip(cols, o)))
env = (L == 0)
print(f"\n  share of pixels: environment {100 * env.mean():.1f}%, entities {100 * (~env).mean():.1f}%")
px = F[env][rng.choice(int(env.sum()), 600000, replace=False)]
print("[environment: walls, floors, ceilings] 8 dominant colours")
km = KMeans(8, n_init=3, random_state=0).fit(srgb2lab(px)); cnt = np.bincount(km.labels_, minlength=8); o = np.argsort(-cnt)
for j in o: c = np.round(px[km.labels_ == j].mean(0)).astype(int); print(f"   #{c[0]:02X}{c[1]:02X}{c[2]:02X}  {100 * cnt[j] / len(px):4.1f}%")

# ------------------------------------------------ E. reserve slots for entities (they are few pixels, plain k-means ignores them)
def kmeans_pal(px_rgb, k, w=None, seed=0):
    lab = srgb2lab(px_rgb); km = KMeans(k, n_init=4, random_state=seed).fit(lab, sample_weight=w)
    return np.stack([np.average(px_rgb[km.labels_ == j].astype(float), axis=0, weights=None if w is None else w[km.labels_ == j]) for j in range(k)]).round().astype(np.uint8)
def hybrid(frames, labels, k_env, k_ent):
    e = labels == 0
    pe = frames[e]; pe = pe[rng.choice(len(pe), min(len(pe), 400000), replace=False)]
    pen = frames[~e]; lab_n = labels[~e]
    w = np.zeros(len(pen))                              # every entity class counts the same, however big it is on screen
    for c in np.unique(lab_n): w[lab_n == c] = 1.0 / (lab_n == c).sum()
    sel = rng.choice(len(pen), min(len(pen), 200000), replace=False, p=w / w.sum())
    return np.vstack([kmeans_pal(pe, k_env), kmeans_pal(pen[sel], k_ent)])
def score(frames, labels, pal):
    q, err = quantise(frames, pal); e = (labels == 0).reshape(-1)
    return float(err[e].mean()), float(err[~e].mean()), float(err.mean())
Ft, Lt = F[te][::3], L[te][::3]
print("\n[16 colours on held-out maps: error on environment pixels / on entity pixels / all]")
trF, trL = F[tr], L[tr]
plain = pal16_tr
for name, p in [("plain k-means (by pixel count)", plain)] + [(f"{ke} environment + {kn} entity colours", hybrid(trF, trL, ke, kn)) for ke, kn in [(12, 4), (10, 6), (8, 8)]]:
    a, b, c = score(Ft, Lt, p); print(f"  {name:36s}: {a:5.1f} / {b:5.1f} / {c:5.1f}")
best = hybrid(F, L, 10, 6)
# order: darkest to lightest
lum = srgb2lab(best)[:, 0]; best = best[np.argsort(lum)]
np.save('pal_hybrid.npy', best)
print("\n[recommended 16: 10 environment + 6 entity colours, dark to light]")
for i, c in enumerate(best): print(f"  {i:2d} #{c[0]:02X}{c[1]:02X}{c[2]:02X}")
