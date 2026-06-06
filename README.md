# Tile Manager

A small C++ library that keeps a **3x3 sliding window** of map tiles in memory
around a moving vehicle. As the vehicle moves across the tile grid, the window
re-centers on the vehicle's tile. Tiles that stay inside the window are reused;
only the newly exposed tiles are read from disk.

Reuse is achieved with a **2D ring buffer**: re-centering rotates the buffer's
origin instead of copying tiles around, so a shift of one row/column only loads
the single new row/column of tiles.

## Dataset

The satellite dataset is downloaded from Kaggle:
https://www.kaggle.com/datasets/rhammell/ships-in-satellite-imagery?resource=download


## Coordinates

Everything is addressed by **grid row / grid column** — there is no latitude or
longitude in the API. Tiles are discovered from files named:

```
grid_<row>_<col>.png      e.g. grid_2_5.png
```

The on-disk numbering can start at any value; on load the coordinates are
normalized so the top-left tile is `(0, 0)`. The bundled `sfbay_cropped/`
dataset is a 3×6 grid.

## Building

Requires CMake (≥ 3.12), a C++17 compiler, and OpenCV.

```bash
mkdir build 
cd build
cmake ..
make -j
```

This produces:

- `libtile_manager.a` — the library
- `tile_demo` — an interactive viewer

## Running the demo

```bash
cd build
./tile_demo [tile_dir]      # defaults to ../sfbay_cropped
```

A window shows the current 3x3 view. Move the window with:

| Key            | Direction |
|----------------|-----------|
| `w` / ↑        | north     |
| `s` / ↓        | south     |
| `a` / ←        | west      |
| `d` / →        | east      |
| `q` / Esc      | quit      |

The center slot `(1, 1)` represents the vehicle's tile. When the window reaches
the edge of the grid, off-grid slots become null and a warning is printed.

## API

```cpp
#include "tile_manager.hpp"

tilemgr::TileManager mgr;
mgr.loadTiles("sfbay_cropped");   // scan directory, build the grid index

// Center the 3x3 window on a grid cell (clamped to stay on the grid).
mgr.update(/*grid_row=*/1, /*grid_col=*/3);

// Or drive the window directly:
mgr.setView(tl_row, tl_col);      // place top-left of the window
mgr.shiftView(drow, dcol);        // move the window by a delta

// Read tiles by view-local coordinates (0..2, 0..2); (0,0) is top-left.
if (auto tile = mgr.at(1, 1)) {
  const cv::Mat& img = tile->image;
}
```

Key methods:

| Method                          | Purpose                                                        |
|---------------------------------|----------------------------------------------------------------|
| `loadTiles(dir)`                | Scan a directory and build the grid index.                     |
| `update(grid_row, grid_col)`    | Re-center the window on a grid cell (clamped to the grid).      |
| `setView(tl_row, tl_col)`       | Place the window's top-left at a logical grid cell.            |
| `shiftView(drow, dcol)`         | Move the window by a row/column delta.                         |
| `at(view_row, view_col)`        | Get the tile at a view-local slot (`nullptr` if off-grid).     |
| `hasNullTiles()`                | True if any slot is off-grid/empty (i.e. at a boundary).       |
| `viewTopLeft()`                 | Logical `(row, col)` of the window's top-left.                 |
| `gridRows()` / `gridCols()`     | Dimensions of the full tile grid.                              |

## How the ring buffer works

The window is stored in a `kRow × kCol` (3x3) array. An `origin_(row,col)`
marks which physical slot holds the logical top-left of the view; logical slot
`(i, j)` maps to physical slot `((origin_row + i) % kRow, (origin_col + j) % kCol)`.

Re-centering advances the origin by the move delta (mod the buffer size) rather
than shifting tiles. Each view slot is then checked: if the physical slot
already holds the tile that belongs there, it is kept; otherwise that one tile
is reloaded. A one-step move therefore touches at most one row or column of
tiles.

## Layout

```
include/tile_manager.hpp   public interface
src/tile_manager.cpp       TileManager implementation (loading + ring buffer)
src/main.cpp               tile_demo interactive viewer
sfbay_cropped/             sample 3x6 tile dataset
```
