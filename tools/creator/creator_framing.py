"""Where each person's face close-up sits on their full-body render (launcher_ui/creator/framing.json).

The launcher's Character page frames the person per body part by moving a camera over the full-body render, and for
the head it dissolves into the face close-up (a separate, sharper game render). This finds, for each person, the
scale and offset that put the close-up over the same head in the full-body render, so the dissolve lines up.

It matches the close-up's face (OpenCV template matching, two templates, must agree) against the full-body render and
keeps only plausible results; people it is unsure of use the file's default placement (the median).

Usage:  python creator_framing.py <launcher_ui/creator>      (needs opencv-python and numpy; reads only the .webp files)
"""
import json, os, sys
import cv2
import numpy as np

FACE_TPL = (0.28, 0.20, 0.72, 0.75)            # the close-up's face region, fractions of the picture
SCALES = np.arange(0.17, 0.26, 0.0025)         # close-up to full-body scale (the studio cameras are fixed: ~0.2)
PLAUSIBLE = {'k': (0.185, 0.23), 'cx': (280, 410), 'cy': (140, 300)}  # full-body pixels (691 x 1037 renders)
CASCADES = ['haarcascade_frontalface_default.xml', 'haarcascade_frontalface_alt2.xml']


def load(path):
    return cv2.imdecode(np.fromfile(path, np.uint8), cv2.IMREAD_GRAYSCALE)


def best_match(full, tpl, x0, y0):
    best = (-1.0, 0.0, 0.0, 0.0)
    for k in SCALES:
        t = cv2.resize(tpl, None, fx=k, fy=k, interpolation=cv2.INTER_AREA)
        _, score, _, at = cv2.minMaxLoc(cv2.matchTemplate(full, t, cv2.TM_CCOEFF_NORMED))
        if score > best[0]:
            best = (float(score), float(k), at[0] - x0 * k, at[1] - y0 * k)
    return best


def main(folder):
    cascades = [cv2.CascadeClassifier(cv2.data.haarcascades + n) for n in CASCADES]
    people, size, face_size = {}, None, None
    for pid in sorted(os.listdir(folder)):
        fp, cp = os.path.join(folder, pid, 'full_000.webp'), os.path.join(folder, pid, 'face_000.webp')
        if not (os.path.isfile(fp) and os.path.isfile(cp)):
            continue
        full, face = load(fp), load(cp)
        size, face_size = (full.shape[1], full.shape[0]), (face.shape[1], face.shape[0])
        upper = full[: int(full.shape[0] * 0.54)]
        fh, fw = face.shape
        x0, y0, x1, y1 = (int(FACE_TPL[0] * fw), int(FACE_TPL[1] * fh), int(FACE_TPL[2] * fw), int(FACE_TPL[3] * fh))
        a = best_match(upper, face[y0:y1, x0:x1], x0, y0)
        # Second opinion: only the detected face (no sky in the template).
        rect = None
        eq = cv2.equalizeHist(face)
        for c, n in zip(cascades, (6, 4)):
            found = c.detectMultiScale(eq, 1.05, n, minSize=(170, 170))
            if len(found):
                rect = max(found, key=lambda r: r[2])
                break
        b = None
        if rect is not None:
            x, y, w, h = (int(v) for v in rect)
            bx0, by0 = max(0, int(x - w * .05)), max(0, int(y - h * .15))
            bx1, by1 = min(fw, int(x + w * 1.05)), min(fh, int(y + h * 1.05))
            b = best_match(upper, face[by0:by1, bx0:bx1], bx0, by0)
        pick = None
        for s, k, fx, fy in [m for m in (b, a) if m]:
            cx, cy = fx + fw * k / 2, fy + fh * k * 0.45
            if (s >= 0.7 and PLAUSIBLE['k'][0] <= k <= PLAUSIBLE['k'][1] and PLAUSIBLE['cx'][0] <= cx <= PLAUSIBLE['cx'][1]
                    and PLAUSIBLE['cy'][0] <= cy <= PLAUSIBLE['cy'][1]):
                pick = (k, fx, fy)
                break
        if pick and a and b and (abs(a[2] - b[2]) > 14 or abs(a[3] - b[3]) > 14) and min(a[0], b[0]) < 0.8:
            pick = None  # the two disagree and neither is sure
        if pick:
            people[pid] = [round(float(pick[0]), 4), round(float(pick[1]), 1), round(float(pick[2]), 1)]
    ks = sorted(v[0] for v in people.values())
    xs = sorted(v[1] for v in people.values())
    ys = sorted(v[2] for v in people.values())
    mid = len(ks) // 2
    doc = {
        'schema': 'sixm.creator.framing.v1',
        'source': 'tools/creator/creator_framing.py',
        'full': list(size), 'face': list(face_size),
        # [scale, x, y]: the close-up's placement on the full-body render, in full-body pixels.
        'default': [float(ks[mid]), float(xs[mid]), float(ys[mid])],
        # The ground line of every full-body render (the studio camera is fixed relative to the person).
        'ground': 0.875,
        'people': people,
    }
    with open(os.path.join(folder, 'framing.json'), 'w', encoding='utf-8') as f:
        json.dump(doc, f, separators=(',', ':'))
    print(f'{len(people)} people placed; default {doc["default"]}')


if __name__ == '__main__':
    main(sys.argv[1])
