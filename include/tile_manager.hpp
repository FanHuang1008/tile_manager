#ifndef TILE_MANAGER_HPP
#define TILE_MANAGER_HPP

#include <array>
#include <memory>
#include <string>
#include <vector>

#include <opencv2/core.hpp>

namespace tilemgr {

// Static metadata describing one tile in the source mosaic.
struct TileInfo {
  std::string filename;

  int grid_col = -1;
  int grid_row = -1;
};

// A tile that has been loaded into memory.
struct Tile {
  TileInfo info;
  cv::Mat image;
};

constexpr int kRow = 3;
constexpr int kCol = 3;

// Manages a 3x3 sliding window of tiles around a moving vehicle, backed by a
// 2D ring buffer so unchanged tiles are reused when the window shifts.
class TileManager {
public:
  TileManager() = default;

  // Scan tile_dir for files named "grid_<row>_<col>.png", recording each tile's
  // metadata and building the (row, col) -> tile index. The discovered
  // coordinates are normalized so the top-left tile is (0, 0). Does not read
  // pixel data; images are loaded lazily as the view moves over them. Returns
  // false if no recognizable tiles are found.
  bool loadTiles(const std::string& tile_dir);

  // Parse a tile filename of the form "grid_<row>_<col>.png", writing the
  // parsed row/column into *grid_row and *grid_col. Returns false if the name
  // does not match that pattern (in which case the outputs are untouched).
  bool extractCoords(const std::string& tile_file, int* grid_row, int* grid_col);

  // Re-center the 3x3 view on grid cell (grid_row, grid_col), i.e. that tile
  // ends up at the center slot of the window. The view is clamped so it stays
  // inside the mosaic. Tiles already in the window are reused; new tiles are
  // loaded from disk. Returns false if the grid cell is out of bounds or the
  // dataset is empty.
  bool update(int grid_row, int grid_col);

  // Place the 3x3 view so its top-left maps to logical grid (tl_row, tl_col).
  // Negative values or values >= grid size are allowed: out-of-grid slots in
  // the view become null. Returns false (no change) if the new view would
  // contain zero on-grid tiles.
  bool setView(int tl_row, int tl_col);

  // Shift the current view top-left by (drow, dcol) tiles. Same boundary
  // semantics as setView. Returns false if the move would leave no on-grid
  // tiles in the view (in which case the view does not change).
  bool shiftView(int drow, int dcol);

  // True if any slot in the current view is null (off-grid or empty).
  bool hasNullTiles() const;

  // True once the view has been placed (by update / setView / shiftView).
  bool initialized() const { return initialized_; }

  // Access a tile in the NxM buffer by view-local coordinates (0..N-1, 0..M-1).
  // Slot (0,0) is the top-left of the current window.
  // Returns nullptr if the slot is empty (uninitialized or off-grid).
  std::shared_ptr<Tile> at(int view_row, int view_col) const;

  // Top-left logical (row, col) of the current 3x3 view in the source grid.
  // Returns (-1, -1) before update() has been called successfully.
  std::pair<int, int> viewTopLeft() const { return {view_grid_row_, view_grid_col_}; }

  int gridRows() const { return grid_rows_; }
  int gridCols() const { return grid_cols_; }

private:
  // Map logical view coords to the physical slot in the 3x3 ring buffer.
  std::pair<int, int> logic_to_physic_coords(int view_row, int view_col) const {
    return {(origin_row_ + view_row) % kRow,
            (origin_col_ + view_col) % kCol};
  }

  // Load tile (grid_row, grid_col) from disk and place into physical slot.
  void loadInto(int buf_row, int buf_col, int grid_row, int grid_col);

  // Shift origin so logical (0,0) maps to a new grid cell, then fill any
  // slots that don't already hold their expected tile.
  void recenter(int new_tl_row, int new_tl_col);

  std::string tile_dir_;

  // All tile metadata, plus a (row, col) -> index lookup.
  std::vector<TileInfo> tiles_;
  std::vector<std::vector<int>> grid_;  // grid_[row][col] = index into tiles_, or -1
  int grid_rows_ = 0;
  int grid_cols_ = 0;

  // 3x3 ring buffer storage.
  std::array<std::array<std::shared_ptr<Tile>, kCol>, kRow> buf_{};
  int origin_row_ = 0;
  int origin_col_ = 0;
  int view_grid_row_ = 0;
  int view_grid_col_ = 0;
  bool initialized_ = false;
};

} // namespace tilemgr

#endif // TILE_MANAGER_HPP