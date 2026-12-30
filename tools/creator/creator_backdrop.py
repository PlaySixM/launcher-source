"""The Character page's backdrop (launcher_ui/creator/backdrop.webp): the studio's sky and coast without a person.

Every full-body render has the person in the middle, so the backdrop is built from the outer columns only: per row,
the median colour of the left and right edges over all people, blended across the row, then blurred.

Usage:  python creator_backdrop.py <launcher_ui/creator>      (needs opencv-python and numpy)
"""
import os, sys
import cv2
import numpy as np


def main(folder):
    edges_l, edges_r, size = [], [], None
    for pid in sorted(os.listdir(folder)):
        p = os.path.join(folder, pid, 'full_000.webp')
        if not os.path.isfile(p):
            continue
        img = cv2.imdecode(np.fromfile(p, np.uint8), cv2.IMREAD_COLOR)
        size = img.shape[:2]
        w = img.shape[1]
        edges_l.append(np.median(img[:, : int(w * .16)], axis=1))
        edges_r.append(np.median(img[:, int(w * .84):], axis=1))
    h, w = size
    left = np.median(np.stack(edges_l), axis=0)    # rows x 3
    right = np.median(np.stack(edges_r), axis=0)
    t = np.linspace(0, 1, w)[None, :, None]
    out = (left[:, None, :] * (1 - t) + right[:, None, :] * t).astype(np.uint8)
    out = cv2.resize(out, (w // 2, h // 2), interpolation=cv2.INTER_AREA)
    out = cv2.GaussianBlur(out, (0, 0), 6)
    ok, buf = cv2.imencode('.webp', out, [cv2.IMWRITE_WEBP_QUALITY, 80])
    buf.tofile(os.path.join(folder, 'backdrop.webp'))
    print('backdrop.webp', out.shape[1], 'x', out.shape[0], len(buf), 'bytes')


if __name__ == '__main__':
    main(sys.argv[1])
