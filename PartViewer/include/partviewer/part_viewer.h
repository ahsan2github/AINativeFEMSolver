#pragma once
// Draws a part with OCCT into an OpenGL framebuffer that somebody else owns. No Qt and no OCCT type appears here.
//
// Threading rule: create, use and destroy a PartViewer on one thread, always with the same OpenGL context current.
// Positions are in pixels from the top left corner.
#include <memory>
#include <string>
#include <vector>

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
  // Overlays a mesh surface (.obj file in mm) as wireframe on top of the current part; an empty path removes the overlay.
  std::string showMesh(const std::string& path);
  void setMeshVisible(bool visible);
  void setColors(Color background, Color edges);

  // Draws into the framebuffer that is bound now. Bind it right before: the other functions may change the binding.
  void render(int width, int height);

  void startRotation(int x, int y);
  void rotate(int x, int y);                      // since startRotation
  void pan(int dx, int dy);
  void zoom(int x, int y, double steps);          // towards the point; one step is one notch of a mouse wheel
  void fit();                                     // the whole part, same direction
  void lookFromCorner();                          // the whole part, in the first direction

  // CAD face picking (active when a .brep part is shown). Face ids are 1-based indices in the BREP shape.
  bool hover(int x, int y);                       // updates hover highlight; returns true if the view should redraw
  bool clearHover();                              // clears hover highlight; returns true if the view should redraw
  std::vector<int> pickFace(int x, int y);        // toggles the face under (x, y) (or clears on empty space); sorted ids
  std::vector<int> selectedFaces() const;         // currently selected 1-based CAD face ids (sorted)
  void clearSelection();                          // clears all selected CAD faces
  int faceCount() const;                          // number of CAD faces in the loaded .brep (0 for .obj or empty)

private:
  struct Impl;
  std::unique_ptr<Impl> m_impl;
};

}  // namespace partviewer
