# Regenerates src/cars.inc from the outline designs in cars.py and car3d.py:  python tools/gen_cars.py
import os, sys
sys.path.insert(0, os.path.dirname(__file__))
import cars, car3d
roles = {'silhouette': 0, 'body': 1, 'detail': 2, 'glass': 3, 'light': 4}
out = ["// Generated from tools/cars.py and tools/car3d.py. x: -1.1..1.1 across, y: 0 ground .. 1 roof, z: forward from the tail.",
       "struct CarLine { unsigned char role, closed, fill; unsigned short start, count; };",
       "enum CarRole { kSilhouette, kBody, kDetail, kWindow, kLight };"]
out.append(f"static const float kCarCam = {car3d.CAM}f, kCarHorizon = {car3d.HOR}f, kCarPivot = {car3d.ZP}f;   // eye distance, eye height, turning point")
for name in cars.CARS:
    parts = car3d.car(name)
    pts, lines = [], []
    for role, closed, p, fill in parts:
        lines.append(f"{{{roles[role]}, {int(closed)}, {int(bool(fill))}, {len(pts)}, {len(p)}}}")
        pts += p
    out.append(f"static const float kCarPts_{name}[] = {{" + ", ".join(f"{x:.3f}f, {y:.3f}f, {z:.3f}f" for x, y, z in pts) + "};")
    out.append(f"static const CarLine kCarLines_{name}[] = {{" + ", ".join(lines) + "};")
out.append("struct CarDesign { const float* pts; const CarLine* lines; int count; };")
out.append("static const CarDesign kCars[] = {" + ", ".join(
    f"{{kCarPts_{n}, kCarLines_{n}, (int)(sizeof(kCarLines_{n}) / sizeof(CarLine))}}" for n in cars.CARS) + "};")
open(os.path.join(os.path.dirname(__file__), '..', 'src', 'cars.inc'), 'w').write("\n".join(out) + "\n")
