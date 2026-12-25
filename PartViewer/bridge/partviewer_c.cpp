// The MSVC side of the bridge: partviewer.dll.
#include "partviewer_c.h"

#include <cstring>
#include <exception>
#include <string>

#include "partviewer/part_viewer.h"

using partviewer::PartViewer;

namespace {
PartViewer& of(void* v) { return *static_cast<PartViewer*>(v); }

void write(const std::string& text, char* out, int size) {
  const std::size_t n = text.size() < std::size_t(size) ? text.size() : std::size_t(size) - 1;
  std::memcpy(out, text.data(), n);
  out[n] = '\0';
}

// Runs f and turns an exception into a text.
template <class F>
void guarded(char* out, int size, F f) {
  std::string error;
  try {
    error = f();
  } catch (const std::exception& e) {
    error = e.what();
  } catch (...) {
    error = "unknown error in the part viewer";
  }
  write(error, out, size);
}
template <class F>
void quiet(F f) {                                 // camera moves: nothing useful to report
  char ignored[1];
  guarded(ignored, 1, [&] { f(); return std::string(); });
}
}  // namespace

void* pv_create(char* error, int size) {
  void* viewer = nullptr;
  guarded(error, size, [&] { viewer = new PartViewer; return std::string(); });
  return viewer;
}
void pv_destroy(void* v) { quiet([&] { delete static_cast<PartViewer*>(v); }); }
void pv_show(void* v, const char* path, char* error, int size) { guarded(error, size, [&] { return of(v).show(path); }); }
void pv_set_colors(void* v, const double* b, const double* e) { quiet([&] { of(v).setColors({b[0], b[1], b[2]}, {e[0], e[1], e[2]}); }); }
void pv_render(void* v, int w, int h, char* error, int size) { guarded(error, size, [&] { of(v).render(w, h); return std::string(); }); }
void pv_start_rotation(void* v, int x, int y) { quiet([&] { of(v).startRotation(x, y); }); }
void pv_rotate(void* v, int x, int y) { quiet([&] { of(v).rotate(x, y); }); }
void pv_pan(void* v, int dx, int dy) { quiet([&] { of(v).pan(dx, dy); }); }
void pv_zoom(void* v, int x, int y, double steps) { quiet([&] { of(v).zoom(x, y, steps); }); }
void pv_fit(void* v) { quiet([&] { of(v).fit(); }); }
void pv_look_from_corner(void* v) { quiet([&] { of(v).lookFromCorner(); }); }
