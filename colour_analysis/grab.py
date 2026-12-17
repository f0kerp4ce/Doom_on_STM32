import os, sys, time, numpy as np, vizdoom as vzd, cv2
d = os.path.dirname(vzd.__file__)
W_, H_ = 128, 56                                 # the 3D view of the STM32 game
MAPS = [("freedoom1.wad", m) for m in ["E1M1","E1M2","E1M3","E1M4","E1M5","E1M6","E2M1","E2M2","E3M1"]] + \
       [("freedoom2.wad", m) for m in ["MAP01","MAP02","MAP03","MAP05","MAP07","MAP10","MAP15","MAP20"]]
STEPS, EVERY = int(sys.argv[1]), int(sys.argv[2])
frames, labs, meta, big = [], [], [], []
classes = {'': 0}
rng = np.random.default_rng(3)
names = {}
t0 = time.time()
for wad, mp in MAPS:
    g = vzd.DoomGame()
    g.set_doom_game_path(os.path.join(d, wad)); g.set_doom_scenario_path(os.path.join(d, wad)); g.set_doom_map(mp)
    g.set_screen_resolution(vzd.ScreenResolution.RES_640X480); g.set_screen_format(vzd.ScreenFormat.RGB24)
    g.set_render_hud(False); g.set_render_weapon(True); g.set_render_crosshair(False); g.set_labels_buffer_enabled(True)
    g.set_window_visible(False); g.set_mode(vzd.Mode.PLAYER); g.set_episode_timeout(0); g.set_doom_skill(3)
    g.set_available_buttons([vzd.Button.MOVE_FORWARD, vzd.Button.TURN_LEFT, vzd.Button.TURN_RIGHT, vzd.Button.ATTACK,
                             vzd.Button.USE, vzd.Button.MOVE_LEFT, vzd.Button.MOVE_RIGHT])
    g.set_seed(int(rng.integers(1, 10**6)))
    try:
        g.init()
    except Exception as e:
        print("skip", wad, mp, e); continue
    got = 0
    for ep in range(3):
        g.new_episode()
        act = [0]*7
        for s in range(STEPS):
            if g.is_episode_finished():
                break
            if s % 6 == 0:                                     # change what the "player" does every 6 steps
                act = [1 if rng.random() < .75 else 0, int(rng.random() < .25), int(rng.random() < .25), int(rng.random() < .15),
                       int(rng.random() < .2), int(rng.random() < .1), int(rng.random() < .1)]
            g.make_action(act, 4)
            if s % EVERY == 0 and not g.is_episode_finished():
                st = g.get_state()
                if st is None: break
                img = st.screen_buffer                          # (480, 640, 3)
                if img.shape[0] == 3: img = np.transpose(img, (1, 2, 0))
                small = cv2.resize(img, (W_ * 5, int(H_ * 5)), interpolation=cv2.INTER_AREA)   # keep a 5x copy for pictures
                frames.append(cv2.resize(img, (W_, H_), interpolation=cv2.INTER_AREA))
                lb = st.labels_buffer
                cm = np.zeros(lb.shape, np.uint8) if lb is not None else np.zeros((480, 640), np.uint8)
                for l in st.labels:                                  # label values are only valid inside this one frame
                    cid = classes.setdefault(l.object_name, len(classes)); cm[lb == l.value] = cid
                labs.append(cv2.resize(cm, (W_, H_), interpolation=cv2.INTER_NEAREST))
                meta.append((wad, mp, ep))
                if len(big) < 400 and rng.random() < .03: big.append(cv2.resize(img, (320, 240), interpolation=cv2.INTER_AREA))
                got += 1
    g.close()
    print(f"{wad} {mp}: {got} frames, {time.time()-t0:.0f}s", flush=True)
np.savez_compressed("frames.npz", frames=np.array(frames), labels=np.array(labs), big=np.array(big),
                    meta=np.array([f"{a}:{b}:{c}" for a, b, c in meta]), class_names=np.array(list(classes.keys())))
print(len(frames), "frames", sorted(classes))
