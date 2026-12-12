#include "logo.h"
#include <stdio.h>

// The ROM filesystem is mounted before the first frame. Read the mark only once.
void draw_mark(int x, int y, int size) {
    enum { SIDE = 56 };
    static Color mark[SIDE][SIDE];
    static bool attempted, loaded;
    if (!attempted) {
        attempted = true;
#ifdef __SWITCH__
        FILE *file = fopen("romfs:/mark.rgba", "rb");
#else
        FILE *file = fopen("romfs/mark.rgba", "rb");
#endif
        if (file) {
            loaded = fread(mark, 1, sizeof(mark), file) == sizeof(mark);
            fclose(file);
        }
    }
    if (!loaded) return;
    for (int row = 0; row < size; ++row)
        for (int col = 0; col < size; ++col)
            gfx_pixel(x + col, y + row, mark[row * SIDE / size][col * SIDE / size]);
}
