#pragma once
// Draws a part with OCCT into an OpenGL framebuffer that somebody else owns. No Qt and no OCCT type appears here.
//
// Threading rule: create, use and destroy a PartViewer on one thread, always with the same OpenGL context current.
// Positions are in pixels from the top left corner.
#include <memory>
#include <string>

namespace partviewer {

struct Color {
  double m_r = 0, m_g = 0, m_b = 0;               // sRGB, 0 to 1
};

class PartViewer {
public:
  PartViewer();                                   // throws std::runtime_error if OpenGL cannot be used
  ~PartViewer();
  PartViewer(const PartViewer&) = delete;
  PartViewer& operator=(const PartViewer&) = delete;

  // Replaces the part by a .brep or .obj file in mm (UTF-8 path); an empty path shows nothing.
  // Returns an error text, or an empty string. The camera keeps its direction and moves only if the part's size changed.
  std::string show(const std::string& path);
  void setColors(Color background, Color edges);

  // Draws into the framebuffer that is bound now. Bind it right before: the other functions may change the binding.
  void render(int width, int height);

  void startRotation(int x, int y);
  void rotate(int x, int y);                      // since startRotation
  void pan(int dx, int dy);
  void zoom(int x, int y, double steps);          // towards the point; one step is one notch of a mouse wheel
  void fit();                                     // the whole part, same direction
  void lookFromCorner();                          // the whole part, in the first direction

private:
  struct Impl;
  std::unique_ptr<Impl> m_impl;
};

}  // namespace partviewer
