#include "tile_manager.hpp"

#include <algorithm>
#include <iostream>
#include <limits>
#include <set>
#include <sstream>
#include <stdexcept>
#include <regex>
#include <filesystem>

#include <opencv2/imgcodecs.hpp>

namespace fs = std::filesystem;

namespace tilemgr {

namespace {

std::string joinPath(const std::string& dir, const std::string& name) {
  if (dir.empty()) return name;
  if (dir.back() == '/') return dir + name;
  return dir + "/" + name;
}

}  // namespace

bool TileManager::loadTiles(const std::string& tile_dir) {
  tile_dir_ = tile_dir;
  tiles_.clear();
  grid_.clear();
  grid_rows_ = grid_cols_ = 0;
  view_grid_row_ = view_grid_col_ = 0;
  origin_row_ = origin_col_ = 0;
  initialized_ = false;

  int min_row = std::numeric_limits<int>::max();
  int min_col = std::numeric_limits<int>::max();
  int max_row = std::numeric_limits<int>::min();
  int max_col = std::numeric_limits<int>::min();

  for (const auto& entry : fs::directory_iterator(tile_dir)) {
    TileInfo info;
    info.filename = entry.path().filename();
    if (!extractCoords(info.filename, &info.grid_row, &info.grid_col)) {
      std::cerr << "TileManager: skipping unrecognized file " << info.filename << "\n";
      continue;
    }

    min_row = std::min(min_row, info.grid_row);
    min_col = std::min(min_col, info.grid_col);
    max_row = std::max(max_row, info.grid_row);
    max_col = std::max(max_col, info.grid_col);
    tiles_.push_back(std::move(info));
    std::cout << "TileManager: loaded metadata for " << tiles_.back().filename << std::endl;
  }

  if (tiles_.empty()) {
    std::cerr << "TileManager: no tiles found in " << tile_dir << "\n";
    return false;
  }

  // Normalize the filename coordinates to a dense, 0-based grid: the top-left
  // tile becomes (0, 0) regardless of how the source files are numbered.
  for (auto& info : tiles_) {
    info.grid_row -= min_row;
    info.grid_col -= min_col;
  }
  grid_rows_ = max_row - min_row + 1;
  grid_cols_ = max_col - min_col + 1;

  // Build the (row, col) -> tiles_ index lookup. grid_[r][c] is -1 for any
  // cell that has no tile on disk.
  grid_.assign(grid_rows_, std::vector<int>(grid_cols_, -1));
  for (int i = 0; i < static_cast<int>(tiles_.size()); ++i) {
    grid_[tiles_[i].grid_row][tiles_[i].grid_col] = i;
  }

  return true;
}


bool TileManager::extractCoords(const std::string& tile_file, int* grid_row, int* grid_col) {
  // Filenames look like "grid_<row>_<col>.png" (e.g. grid_2_5.png).
  std::regex re("grid_(\\d+)_(\\d+)\\.png");
  std::smatch match;
  if (!std::regex_search(tile_file, match, re)) {
    return false;
  }

  *grid_row = std::stoi(match[1]);
  *grid_col = std::stoi(match[2]);

  return true;
}

void TileManager::loadInto(int buf_row, int buf_col,
                           int grid_row, int grid_col) {
  if (grid_row < 0 || grid_row >= grid_rows_ || grid_col < 0 ||
      grid_col >= grid_cols_) {
    buf_[buf_row][buf_col].reset();
    return;
  }

  const int idx = grid_[grid_row][grid_col];
  if (idx < 0) {
    buf_[buf_row][buf_col].reset();
    return;
  }

  const TileInfo& info = tiles_[idx];
  auto tile = std::make_shared<Tile>();
  tile->info = info;
  tile->image = cv::imread(joinPath(tile_dir_, info.filename));
  if (tile->image.empty()) {
    std::cerr << "TileManager: failed to read " << info.filename << "\n";
  }
  buf_[buf_row][buf_col] = std::move(tile);
}

void TileManager::recenter(int new_grid_row, int new_grid_col) {
  // First-time placement: load all 9 slots fresh, leave origin at (0,0).
  if (!initialized_) {
    origin_row_ = 0;
    origin_col_ = 0;
    for (int i = 0; i < kRow; ++i) {
      for (int j = 0; j < kCol; ++j) {
        loadInto(i, j, new_grid_row + i, new_grid_col + j);
      }
    }
    view_grid_row_ = new_grid_row;
    view_grid_col_ = new_grid_col;
    initialized_ = true;
    return;
  }

  const int drow = new_grid_row - view_grid_row_;
  const int dcol = new_grid_col - view_grid_col_;
  if (drow == 0 && dcol == 0) {
    return;
  }

  // Ring-buffer trick: rotating the origin is logically the same as shifting
  // the view by (drow, dcol). Slots whose previous tile is still inside the
  // new view stay put; the rest get evicted/reloaded.
  //
  // After the rotation, logical view slot (i, j) maps to physical slot
  // ((origin_row_ + i) % kRow, (origin_col_ + j) % kCol). To shift the view by
  // +drow rows we advance origin_row_ by drow mod kRow.
  auto modPos = [](int v, int m) { return ((v % m) + m) % m; };
  origin_row_ = (origin_row_ + modPos(drow, kRow)) % kRow;
  origin_col_ = (origin_col_ + modPos(dcol, kCol)) % kCol;
  view_grid_row_ = new_grid_row;
  view_grid_col_ = new_grid_col;

  // Walk every view slot. If the physical slot already holds the right tile,
  // reuse it; otherwise reload.
  for (int i = 0; i < kRow; ++i) {
    for (int j = 0; j < kCol; ++j) {
      const int grow = view_grid_row_ + i;
      const int gcol = view_grid_col_ + j;

      // If current slot goes out-of-bounds, wrap to the opposite edge of the grid.
      auto [prow, pcol] = logic_to_physic_coords(i, j);
      const auto& cur = buf_[prow][pcol];
      if (cur && cur->info.grid_row == grow && cur->info.grid_col == gcol) {
        continue;
      }
      loadInto(prow, pcol, grow, gcol);
    }
  }
}

bool TileManager::update(int grid_row, int grid_col) {
  if (tiles_.empty()) return false;
  if (grid_row < 0 || grid_row >= grid_rows_ ||
      grid_col < 0 || grid_col >= grid_cols_) {
    return false;
  }

  // Center the 3x3 view on the vehicle's tile: it ends up at the center view
  // slot (1, 1). Clamp to keep the window inside the mosaic.
  int new_grid_row = grid_row - kRow / 2;
  int new_grid_col = grid_col - kCol / 2;
  new_grid_row = std::max(0, std::min(new_grid_row, grid_rows_ - kRow));
  new_grid_col = std::max(0, std::min(new_grid_col, grid_cols_ - kCol));

  recenter(new_grid_row, new_grid_col);
  return true;
}

bool TileManager::setView(int tl_row, int tl_col) {
  if (tiles_.empty()) return false;
  // Reject only if the view would contain zero on-grid tiles.
  if (tl_row + kRow <= 0 || tl_row >= grid_rows_ ||
      tl_col + kCol <= 0 || tl_col >= grid_cols_) {
    return false;
  }
  recenter(tl_row, tl_col);
  return true;
}

bool TileManager::shiftView(int drow, int dcol) {
  if (!initialized_) return setView(drow, dcol);
  return setView(view_grid_row_ + drow, view_grid_col_ + dcol);
}

bool TileManager::hasNullTiles() const {
  for (int i = 0; i < kRow; ++i) {
    for (int j = 0; j < kCol; ++j) {
      if (!at(i, j)) return true;
    }
  }
  return false;
}

std::shared_ptr<Tile> TileManager::at(int view_row, int view_col) const {
  if (view_row < 0 || view_row >= kRow ||
      view_col < 0 || view_col >= kCol) {
    return nullptr;
  }

  auto [prow, pcol] = logic_to_physic_coords(view_row, view_col);
  return buf_[prow][pcol];
}

} // namespace tilemgr
