# 60 loose files, and 60 more in a .pk4, each with its own text
python3 - "$WORK/content" <<'PY'
import os, sys, zipfile
root = sys.argv[1]
os.makedirs(os.path.join(root, "threadtest"), exist_ok=True)
for i in range(60):
    with open(os.path.join(root, "threadtest", "loose%02d.txt" % i), "w") as f:
        f.write(("loose file %d\n" % i) * (50 + i))
with zipfile.ZipFile(os.path.join(root, "threadtest.pk4"), "w", zipfile.ZIP_DEFLATED) as z:
    for i in range(60):
        z.writestr("threadtest/packed%02d.txt" % i, ("packed file %d\n" % i) * (50 + i))
PY
