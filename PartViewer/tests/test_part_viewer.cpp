// Draws into a framebuffer of a hidden window, like the GUI does, and looks at the pixels. No Qt.
//   PARTVIEWER_SHOTS=<folder>   saves the pictures as .bmp
#define WIN32_LEAN_AND_MEAN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <GL/gl.h>

#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <vector>

#include <BRepAlgoAPI_Cut.hxx>
#include <BRepPrimAPI_MakeBox.hxx>
#include <BRepPrimAPI_MakeCylinder.hxx>
#include <BRepTools.hxx>

#include "partviewer/part_viewer.h"

using partviewer::PartViewer;
static int failures = 0;
#define CHECK(x) \
  do { if (!(x)) { ++failures; std::cerr << __FILE__ << ":" << __LINE__ << ": " #x "\n"; } } while (0)

constexpr int kWidth = 800, kHeight = 500;
constexpr GLenum FRAMEBUFFER = 0x8D40, RENDERBUFFER = 0x8D41, COLOR0 = 0x8CE0, DEPTH_STENCIL = 0x821A, D24S8 = 0x88F0;

struct Target {                                   // window, context and framebuffer
  HWND m_hwnd = CreateWindowA("STATIC", "", WS_POPUP, 0, 0, kWidth, kHeight, nullptr, nullptr, nullptr, nullptr);
  HDC m_dc = GetDC(m_hwnd);
  HGLRC m_rc = nullptr;
  GLuint m_fbo = 0;
  void(APIENTRY* m_bind)(GLenum, GLuint) = nullptr;
  Target() {
    PIXELFORMATDESCRIPTOR format{};
    format.nSize = sizeof format;
    format.nVersion = 1;
    format.dwFlags = PFD_DRAW_TO_WINDOW | PFD_SUPPORT_OPENGL | PFD_DOUBLEBUFFER;
    format.cColorBits = 32;
    format.cDepthBits = 24;
    format.cStencilBits = 8;
    SetPixelFormat(m_dc, ChoosePixelFormat(m_dc, &format), &format);
    m_rc = wglCreateContext(m_dc);
    wglMakeCurrent(m_dc, m_rc);
    const auto gen = (void(APIENTRY*)(GLsizei, GLuint*))wglGetProcAddress("glGenFramebuffers");
    m_bind = (void(APIENTRY*)(GLenum, GLuint))wglGetProcAddress("glBindFramebuffer");
    const auto genR = (void(APIENTRY*)(GLsizei, GLuint*))wglGetProcAddress("glGenRenderbuffers");
    const auto bindR = (void(APIENTRY*)(GLenum, GLuint))wglGetProcAddress("glBindRenderbuffer");
    const auto store = (void(APIENTRY*)(GLenum, GLenum, GLsizei, GLsizei))wglGetProcAddress("glRenderbufferStorage");
    const auto attach = (void(APIENTRY*)(GLenum, GLenum, GLenum, GLuint))wglGetProcAddress("glFramebufferRenderbuffer");
    GLuint rb[2] = {};
    gen(1, &m_fbo);
    genR(2, rb);
    m_bind(FRAMEBUFFER, m_fbo);
    bindR(RENDERBUFFER, rb[0]);
    store(RENDERBUFFER, GL_RGBA8, kWidth, kHeight);
    attach(FRAMEBUFFER, COLOR0, RENDERBUFFER, rb[0]);
    bindR(RENDERBUFFER, rb[1]);
    store(RENDERBUFFER, D24S8, kWidth, kHeight);
    attach(FRAMEBUFFER, DEPTH_STENCIL, RENDERBUFFER, rb[1]);
  }
  ~Target() {
    wglMakeCurrent(nullptr, nullptr);
    wglDeleteContext(m_rc);
    DestroyWindow(m_hwnd);
  }
};

struct Picture {
  std::vector<unsigned char> m_bgr = std::vector<unsigned char>(kWidth * kHeight * 3);
  int m_covered = 0;                              // pixels that are not background (white), without the axes corner
  double m_centerX = 0;
  bool operator==(const Picture& other) const { return m_bgr == other.m_bgr; }
};

static Target* target = nullptr;

static Picture draw(PartViewer& viewer, const char* name) {
  target->m_bind(FRAMEBUFFER, target->m_fbo);
  viewer.render(kWidth, kHeight);
  target->m_bind(FRAMEBUFFER, target->m_fbo);
  Picture picture;
  glPixelStorei(GL_PACK_ALIGNMENT, 1);
  glReadPixels(0, 0, kWidth, kHeight, 0x80E0 /*GL_BGR*/, GL_UNSIGNED_BYTE, picture.m_bgr.data());
  for (int y = 0; y < kHeight; ++y)
    for (int x = 0; x < kWidth; ++x) {
      if (x > kWidth - 130 && y < 130) continue;
      const unsigned char* pixel = &picture.m_bgr[3 * (y * kWidth + x)];
      if (pixel[0] < 250 || pixel[1] < 250 || pixel[2] < 250) ++picture.m_covered, picture.m_centerX += x;
    }
  if (picture.m_covered) picture.m_centerX /= picture.m_covered;
  if (const char* folder = std::getenv("PARTVIEWER_SHOTS")) {
    BITMAPFILEHEADER fileHeader{0x4D42, DWORD(54 + picture.m_bgr.size()), 0, 0, 54};
    BITMAPINFOHEADER infoHeader{sizeof infoHeader, kWidth, kHeight, 1, 24, BI_RGB, 0, 0, 0, 0, 0};
    std::ofstream os(std::filesystem::path(folder) / (std::string(name) + ".bmp"), std::ios::binary);
    os.write(reinterpret_cast<char*>(&fileHeader), sizeof fileHeader).write(reinterpret_cast<char*>(&infoHeader), sizeof infoHeader);
    os.write(reinterpret_cast<char*>(picture.m_bgr.data()), std::streamsize(picture.m_bgr.size()));
  }
  return picture;
}

int main() try {
  const auto dir = std::filesystem::temp_directory_path() / "fem3d_partviewer_test";
  std::filesystem::create_directories(dir);
  const std::string brep = (dir / "plate.brep").generic_u8string(), obj = (dir / "cube.obj").generic_u8string();
  const TopoDS_Shape plate = BRepAlgoAPI_Cut(BRepPrimAPI_MakeBox(20., 10., 3.).Shape(),
      BRepPrimAPI_MakeCylinder(gp_Ax2(gp_Pnt(14, 5, -1), gp_Dir(0, 0, 1)), 2.5, 5).Shape()).Shape();
  BRepTools::Write(plate, brep.c_str());
  std::ofstream(obj) << "v 0 0 0\nv 1 0 0\nv 1 1 0\nv 0 1 0\nv 0 0 1\nv 1 0 1\nv 1 1 1\nv 0 1 1\n"
                        "f 1 4 3 2\nf 5 6 7 8\nf 1 2 6 5\nf 2 3 7 6\nf 3 4 8 7\nf 4 1 5 8\n";
  std::ofstream(dir / "bad.obj") << "v 0 0 0\nf 1 2 3\n";

  Target window;
  target = &window;
  {
    PartViewer viewer;
    viewer.setColors({1, 1, 1}, {0.1, 0.1, 0.1});
    CHECK(draw(viewer, "empty").m_covered == 0);

    CHECK(viewer.show(brep).empty());
    CHECK(viewer.faceCount() == 7);                                                     // 6 box faces + 1 cylindrical hole
    const Picture first = draw(viewer, "part");
    CHECK(first.m_covered > kWidth * kHeight / 10 && first.m_covered < kWidth * kHeight * 9 / 10);
    CHECK(std::abs(first.m_centerX - kWidth / 2) < 60);

    // Pick a face near the centre of the plate; clicking it again toggles it off.
    const auto picked = viewer.pickFace(kWidth / 2, kHeight / 2);
    CHECK(picked.size() == 1 && picked[0] >= 1 && picked[0] <= viewer.faceCount());
    const Picture highlighted = draw(viewer, "selected_face");
    CHECK(!(highlighted == first));
    CHECK(viewer.pickFace(kWidth / 2, kHeight / 2).empty());
    CHECK(viewer.selectedFaces().empty());

    // Overlay a mesh wireframe on top of the CAD geometry (and toggle visibility).
    const std::string plateMesh = (dir / "plate_mesh.obj").generic_u8string();
    std::ofstream(plateMesh) << "v 0 0 3\nv 10 0 3\nv 20 0 3\nv 0 10 3\nv 10 10 3\nv 20 10 3\n"
                                "f 1 2 5 4\nf 2 3 6 5\n";
    CHECK(viewer.showMesh(plateMesh).empty());
    const Picture withMesh = draw(viewer, "with_mesh");
    CHECK(!(withMesh == first));
    viewer.setMeshVisible(false);
    CHECK(draw(viewer, "mesh_hidden") == first);
    viewer.setMeshVisible(true);
    CHECK(viewer.showMesh("").empty());

    viewer.startRotation(400, 250);
    viewer.rotate(520, 200);
    const Picture turned = draw(viewer, "rotated");
    CHECK(!(turned == first) && turned.m_covered > kWidth * kHeight / 20);
    viewer.pan(100, 0);
    CHECK(std::abs(draw(viewer, "panned").m_centerX - turned.m_centerX - 100) < 15);    // follows the mouse
    viewer.zoom(400, 250, -4);
    CHECK(draw(viewer, "zoomed_out").m_covered < turned.m_covered * 3 / 4);
    CHECK(viewer.show(brep).empty());                                                   // same size: the camera stays
    CHECK(draw(viewer, "again").m_covered < turned.m_covered * 3 / 4);
    viewer.lookFromCorner();
    CHECK(std::abs(draw(viewer, "corner").m_covered - first.m_covered) < first.m_covered / 50);

    CHECK(viewer.show(obj).empty());
    CHECK(viewer.faceCount() == 0);
    CHECK(draw(viewer, "mesh").m_covered > kWidth * kHeight / 10);                                 // fitted to the new size

    CHECK(!viewer.show((dir / "bad.obj").generic_u8string()).empty());
    CHECK(!viewer.show((dir / "missing.brep").generic_u8string()).empty());
    CHECK(draw(viewer, "after_error").m_covered == 0);
    CHECK(viewer.show("").empty());
  }
  { PartViewer second; CHECK(second.show(brep).empty()); }                         // the first one cleaned up
  std::filesystem::remove_all(dir);
  std::cout << (failures ? "FAILED\n" : "all part viewer tests passed\n");
  return failures != 0;
} catch (const std::exception& error) {
  std::cerr << error.what() << "\n";
  return 1;
}
