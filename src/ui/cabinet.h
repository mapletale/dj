#pragma once
#include "canvas.h"
#include "layout.h"

// The body of the machine: walnut, chrome, glowing plastic. Painted once per window size.
QImage walnut(int w, int h, double scale);
Sprite paintCabinet(const Layout &L, double dpr);  // the window in it is a hole
Sprite paintGlow(const Layout &L, double dpr);     // light of the tubes, laid over the cabinet
Sprite paintWall(const Layout &L, double dpr);     // the cloth behind the records
Sprite paintGlass(const Layout &L, double dpr);
