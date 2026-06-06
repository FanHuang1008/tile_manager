#include <cstdio>
#include <iostream>
#include <string>
#include <termios.h>
#include <unistd.h>

#include <opencv2/highgui.hpp>
#include <opencv2/imgproc.hpp>

#include "tile_manager.hpp"

namespace auxiliary {
  int readKey();
  void printView(const tilemgr::TileManager& mgr);
  cv::Mat buildViewImage(const tilemgr::TileManager& mgr);
  void printHelp();
}  // namespace auxiliary

int main(int argc, char** argv) {
  std::string tile_dir = "../sfbay_cropped";
  if (argc > 1) tile_dir = argv[1];


  tilemgr::TileManager mgr;
  if (!mgr.loadTiles(tile_dir)) {
    std::cerr << "Failed to load tiles from " << tile_dir << "\n";
    return 1;
  }

  std::printf("Loaded %dx%d tile grid from %s\n", mgr.gridRows(),
              mgr.gridCols(), tile_dir.c_str());

  // Start with the view centered on the mosaic.
  const int start_row = (mgr.gridRows() - tilemgr::kRow) / 2;
  const int start_col = (mgr.gridCols() - tilemgr::kCol) / 2;
  if (!mgr.setView(start_row, start_col)) {
    std::cerr << "Could not place initial view.\n";
    return 1;
  }

  // auxiliary::printHelp();
  // auxiliary::printView(mgr);
  cv::Mat view_image = auxiliary::buildViewImage(mgr);
  if (!view_image.empty()) {
    cv::imshow("3x3 View", view_image);
    cv::waitKey(10);
  }

  if (mgr.hasNullTiles()) {
    std::printf("WARNING: %d tile slot(s) are off the map.\n",
                [&] {
                  int n = 0;
                  for (int i = 0; i < tilemgr::kRow; ++i)
                    for (int j = 0; j < tilemgr::kCol; ++j)
                      if (!mgr.at(i, j)) ++n;
                  return n;
                }());
  }

  while (true) {
    std::printf("\n[w/a/s/d, arrows, q]> ");
    std::fflush(stdout);
    int k = auxiliary::readKey();
    std::printf("\n");

    int drow = 0, dcol = 0;
    switch (k) {
      case 'w': case 'W': drow = -1; break;
      case 's': case 'S': drow = +1; break;
      case 'a': case 'A': dcol = -1; break;
      case 'd': case 'D': dcol = +1; break;
      case 'q': case 'Q': case 27: case EOF:
        std::printf("Bye.\n");
        return 0;
      case 'h': case '?':
        auxiliary::printHelp();
        continue;
      default:
        std::printf("(unknown key: %d)\n", k);
        continue;
    }

    if (!mgr.shiftView(drow, dcol)) {
      std::printf(
          "WARNING: cannot move further — the entire view would be off the "
          "map.\n");
      continue;
    }

    // auxiliary::printView(mgr);
    cv::Mat view_image = auxiliary::buildViewImage(mgr);
    if (!view_image.empty()) {
      cv::imshow("3x3 View", view_image);
      cv::waitKey(10);
    }

    int nulls = 0;
    for (int i = 0; i < tilemgr::kRow; ++i)
      for (int j = 0; j < tilemgr::kCol; ++j)
        if (!mgr.at(i, j)) ++nulls;
    if (nulls > 0) {
      std::printf(
          "WARNING: boundary reached — %d of %d slots are null (off-map).\n",
          nulls, tilemgr::kRow * tilemgr::kCol);
    }
  }
}

namespace auxiliary {
  int readKey() {
    if (!isatty(STDIN_FILENO)) return std::getchar();

    termios oldt{};
    tcgetattr(STDIN_FILENO, &oldt);
    termios newt = oldt;
    newt.c_lflag &= ~static_cast<tcflag_t>(ICANON | ECHO);
    tcsetattr(STDIN_FILENO, TCSANOW, &newt);

    int c = std::getchar();
    if (c == 27) {  // ESC -> maybe arrow key
      int c2 = std::getchar();
      if (c2 == '[') {
        int c3 = std::getchar();
        tcsetattr(STDIN_FILENO, TCSANOW, &oldt);
        switch (c3) {
          case 'A': return 'w';  // up
          case 'B': return 's';  // down
          case 'C': return 'd';  // right
          case 'D': return 'a';  // left
          default: return c3;
        }
      }
      tcsetattr(STDIN_FILENO, TCSANOW, &oldt);
      return c2;
    }
    tcsetattr(STDIN_FILENO, TCSANOW, &oldt);
    return c;
  }

  void printView(const tilemgr::TileManager& mgr) {
    auto [tl_row, tl_col] = mgr.viewTopLeft();
    std::printf(
        "\n--- view top-left=(row=%d, col=%d) ---\n",
        tl_row, tl_col);
  
    // Mark the "vehicle" cell (view slot (1,1)) with a leading '*'.
    for (int i = 0; i < tilemgr::kRow; ++i) {
      std::printf("  ");
      for (int j = 0; j < tilemgr::kCol; ++j) {
        const char marker = (i == 1 && j == 1) ? '*' : ' ';
        const bool center = (i >= 1 && i <= 2 && j >= 1 && j <= 2);

        const char left_bracket = center ? '{' : '[';
        const char right_bracket = center ? '}' : ']';

        auto t = mgr.at(i, j);
        if (!t) {
          std::printf("%c%c NULL %c ", 
                      left_bracket, 
                      marker,
                      right_bracket);
        }
        else {
          std::printf("%c%c r%02d,c%01d %dx%d %c ",
                      left_bracket, marker,
                      t->info.grid_row,
                      t->info.grid_col,
                      t->image.cols,
                      t->image.rows,
                      right_bracket);
        }
      }
      std::printf("\n");
    }
  }

  cv::Mat buildViewImage(const tilemgr::TileManager& mgr) {
    constexpr int rows = tilemgr::kRow;
    constexpr int cols = tilemgr::kCol;

    // Derive the cell size from the first non-empty tile so the mosaic adapts
    // to whatever resolution the source tiles happen to be.
    int tile_w = 0, tile_h = 0;
    for (int r = 0; r < rows && tile_w == 0; ++r) {
      for (int c = 0; c < cols && tile_w == 0; ++c) {
        auto t = mgr.at(r, c);
        if (t && !t->image.empty()) {
          tile_w = t->image.cols;
          tile_h = t->image.rows;
        }
      }
    }
    if (tile_w == 0) return {};  // nothing to show

    cv::Mat canvas(tile_h * rows, tile_w * cols, CV_8UC3, cv::Scalar(0, 0, 0));

    for (int r = 0; r < rows; ++r) {
      for (int c = 0; c < cols; ++c) {
        auto t = mgr.at(r, c);
        if (!t || t->image.empty()) {
          continue;
        }

        // Tile sizes can differ by a pixel; fit each one into its cell.
        cv::Mat cell;
        if (t->image.cols == tile_w && t->image.rows == tile_h) {
          cell = t->image;
        } else {
          cv::resize(t->image, cell, cv::Size(tile_w, tile_h));
        }
        cell.copyTo(canvas(cv::Rect(c * tile_w, r * tile_h, tile_w, tile_h)));
      }
    }

    cv::Mat resized_canvas;
    cv::resize(canvas, resized_canvas, cv::Size(), 0.5, 0.5, cv::INTER_AREA);
    return resized_canvas;
  }

  void printHelp() {
    std::printf(
        "Controls: w/up=north  s/down=south  a/left=west  d/right=east  "
        "q=quit\n"
        "The '*' marks the vehicle (view slot (1,1)).\n");
  }
}  // namespace auxiliary
