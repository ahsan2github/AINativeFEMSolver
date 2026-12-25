// The MSVC side of the bridge: partviewer.dll.
#include "partviewer_c.h"

#include <cstring>
#include <exception>
#include <string>

#include "partviewer/part_viewer.h"

using partviewer::PartViewer;

namespace {
PartViewer& of(void* viewer) { return *static_cast<PartViewer*>(viewer); }

void write(const std::string& text, char* out, int size) {
  const std::size_t length = text.size() < std::size_t(size) ? text.size() : std::size_t(size) - 1;
  std::memcpy(out, text.data(), length);
  out[length] = '\0';
}

// Runs the action and turns an exception into a text.
template <class F>
void guarded(char* out, int size, F action) {
  std::string error;
  try {
    error = action();
  } catch (const std::exception& exception) {
    error = exception.what();
  } catch (...) {
    error = "unknown error in the part viewer";
  }
  write(error, out, size);
}
template <class F>
void quiet(F action) {                                 // camera moves: nothing useful to report
  char ignored[1];
  guarded(ignored, 1, [&] { action(); return std::string(); });
}
}  // namespace

void* pv_create(char* error, int size) {
  void* viewer = nullptr;
  guarded(error, size, [&] { viewer = new PartViewer; return std::string(); });
  return viewer;
}
void pv_destroy(void* viewer) { quiet([&] { delete static_cast<PartViewer*>(viewer); }); }
void pv_show(void* viewer, const char* path, char* error, int size) { guarded(error, size, [&] { return of(viewer).show(path); }); }
void pv_set_colors(void* viewer, const double* background, const double* edges) { quiet([&] { of(viewer).setColors({background[0], background[1], background[2]}, {edges[0], edges[1], edges[2]}); }); }
void pv_render(void* viewer, int width, int height, char* error, int size) { guarded(error, size, [&] { of(viewer).render(width, height); return std::string(); }); }
void pv_start_rotation(void* viewer, int x, int y) { quiet([&] { of(viewer).startRotation(x, y); }); }
void pv_rotate(void* viewer, int x, int y) { quiet([&] { of(viewer).rotate(x, y); }); }
void pv_pan(void* viewer, int dx, int dy) { quiet([&] { of(viewer).pan(dx, dy); }); }
void pv_zoom(void* viewer, int x, int y, double steps) { quiet([&] { of(viewer).zoom(x, y, steps); }); }
void pv_fit(void* viewer) { quiet([&] { of(viewer).fit(); }); }
void pv_look_from_corner(void* viewer) { quiet([&] { of(viewer).lookFromCorner(); }); }
