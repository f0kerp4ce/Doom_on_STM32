import numpy as np, json, sys
sys.path.insert(0, '/mnt/user-data/outputs')
import matplotlib; matplotlib.use('Agg')
import matplotlib.pyplot as plt
import framecodec as fc
exec(open('analyse.py').read().split("rng = np.random.default_rng(0)")[0].split("out = {}")[1])   # srgb2lab only
z = np.load('frames.npz'); F = z['frames']; meta = z['meta']
pal = np.load('pal16.npy'); cov = np.load('cov16.npy'); res = json.load(open('results.json'))
def quant(frames, p):
    lp = srgb2lab(p); X = srgb2lab(frames.reshape(-1, 3)); d = ((X[:, None, :] - lp[None]) ** 2).sum(-1); return d.argmin(1).reshape(frames.shape[:-1])
# 8 colour palette (3 bit) for comparison
from sklearn.cluster import KMeans
cols = F[::4].reshape(-1, 3)[::7]; km = KMeans(8, n_init=4, random_state=0).fit(srgb2lab(cols))
pal8 = np.stack([cols[km.labels_ == j].mean(0) for j in range(8)]).round().astype(np.uint8)
maps = sorted(set(m.rsplit(':', 1)[0] for m in meta)); pick = []
for mp in ['freedoom1.wad:E1M1', 'freedoom1.wad:E2M1', 'freedoom2.wad:MAP02', 'freedoom2.wad:MAP05', 'freedoom2.wad:MAP15', 'freedoom2.wad:MAP20']:
    ids = [i for i, m in enumerate(meta) if m.startswith(mp)]; pick.append(ids[len(ids) // 2])
fig = plt.figure(figsize=(15, 7.4), constrained_layout=True)
gs = fig.add_gridspec(4, 6, height_ratios=[2.6, 1.0, 1.0, 1.0])
ax = fig.add_subplot(gs[0, :3]); ax.set_title("the 16 most important colours (share of all pixels)")
for i, (c, w) in enumerate(zip(pal, cov)):
    ax.add_patch(plt.Rectangle((i, 0), 1, 1, color=c / 255)); ax.text(i + .5, -.12, f"#{c[0]:02X}{c[1]:02X}{c[2]:02X}", ha='center', va='top', fontsize=6.5, rotation=90)
    ax.text(i + .5, .5, f"{100 * w:.1f}%", ha='center', va='center', fontsize=7, color='white' if c.mean() < 128 else 'black')
ax.set_xlim(0, 16); ax.set_ylim(-.7, 1); ax.axis('off')
ax = fig.add_subplot(gs[0, 3]); v = res['svd_rgb']['var']; vl = res['svd_lab']['var']
ax.bar(np.arange(3) - .2, np.array(v) * 100, .4, label='sRGB'); ax.bar(np.arange(3) + .2, np.array(vl) * 100, .4, label='Lab'); ax.set_xticks(range(3)); ax.set_xticklabels(['bright-\nness', 'warm-\ncool', 'other'], fontsize=8)
ax.set_ylabel('% of colour variance'); ax.set_title('SVD of pixel colours'); ax.legend(fontsize=7)
ax = fig.add_subplot(gs[0, 4]); ax.plot(np.arange(1, 41), np.array(res['hist']['cumC'][:40]) * 100); ax.axhline(90, color='grey', ls=':'); ax.set_xlabel('components'); ax.set_ylabel('% of frame-to-frame variation'); ax.set_title('SVD of colour histograms\n(2778 frames x 512 colour bins)', fontsize=9)
ax = fig.add_subplot(gs[0, 5]); c = np.array(res['curve']); ax.plot(c[:, 0], c[:, 1], 'o-', label='mean'); ax.plot(c[:, 0], c[:, 2], 's--', label='95th pct'); ax.axvline(16, color='grey', ls=':'); ax.axhline(2.3, color='r', ls=':', lw=.8)
ax.set_xlabel('palette size'); ax.set_ylabel('colour error (Lab)'); ax.set_title('error on levels not used\nto make the palette', fontsize=9); ax.legend(fontsize=7)
for j, i in enumerate(pick):
    a = fig.add_subplot(gs[1 + j // 2, (j % 2) * 3: (j % 2) * 3 + 3]); 
    tri = np.hstack([F[i], pal[quant(F[i:i + 1], pal)[0]], pal8[quant(F[i:i + 1], pal8)[0]]])
    a.imshow(tri, interpolation='nearest'); a.set_title(f"{meta[i].split(':')[1]}:  original | 16 colours | 8 colours", fontsize=9); a.axis('off')
fig.savefig('doom_colours.png', dpi=100)
# RLE cost of the quantised real frames (textured, so a worst case for the game's own look)
sizes = []
for i in range(0, len(F), 7):
    idx = quant(F[i:i + 1], pal)[0].astype(np.uint8); full = np.zeros((64, 128), np.uint8); full[:56] = idx
    sizes.append(len(fc.encode_rle(fc.frame_of(full))))
print("RLE on 16-colour real textured frames: avg %d B, max %d B (of 4096), saved %d%%" % (np.mean(sizes), max(sizes), 100 * (1 - np.mean(sizes) / 4096)))
