// The other side of the bridge: the class PartViewer for a program that is not built with MSVC. Calls partviewer.dll.
#include <stdexcept>

#include "partviewer/part_viewer.h"
#include "partviewer_c.h"

namespace partviewer {

struct PartViewer::Impl {
  void* m_handle = nullptr;
  char m_error[1024] = "";
};

PartViewer::PartViewer() : m_impl(std::make_unique<Impl>()) {
  m_impl->m_handle = pv_create(m_impl->m_error, sizeof m_impl->m_error);
  if (!m_impl->m_handle) throw std::runtime_error(m_impl->m_error);
}
PartViewer::~PartViewer() { pv_destroy(m_impl->m_handle); }
std::string PartViewer::show(const std::string& path) {
  pv_show(m_impl->m_handle, path.c_str(), m_impl->m_error, sizeof m_impl->m_error);
  return m_impl->m_error;
}
void PartViewer::setColors(Color background, Color edges) {
  const double backgroundRgb[] = {background.m_r, background.m_g, background.m_b}, edgesRgb[] = {edges.m_r, edges.m_g, edges.m_b};
  pv_set_colors(m_impl->m_handle, backgroundRgb, edgesRgb);
}
void PartViewer::render(int width, int height) {
  pv_render(m_impl->m_handle, width, height, m_impl->m_error, sizeof m_impl->m_error);
  if (m_impl->m_error[0]) throw std::runtime_error(m_impl->m_error);
}
void PartViewer::startRotation(int x, int y) { pv_start_rotation(m_impl->m_handle, x, y); }
void PartViewer::rotate(int x, int y) { pv_rotate(m_impl->m_handle, x, y); }
void PartViewer::pan(int dx, int dy) { pv_pan(m_impl->m_handle, dx, dy); }
void PartViewer::zoom(int x, int y, double steps) { pv_zoom(m_impl->m_handle, x, y, steps); }
void PartViewer::fit() { pv_fit(m_impl->m_handle); }
void PartViewer::lookFromCorner() { pv_look_from_corner(m_impl->m_handle); }

}  // namespace partviewer
