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

constexpr int W = 800, H = 500;
constexpr GLenum FRAMEBUFFER = 0x8D40, RENDERBUFFER = 0x8D41, COLOR0 = 0x8CE0, DEPTH_STENCIL = 0x821A, D24S8 = 0x88F0;

struct Target {                                   // window, context and framebuffer
  HWND hwnd = CreateWindowA("STATIC", "", WS_POPUP, 0, 0, W, H, nullptr, nullptr, nullptr, nullptr);
  HDC dc = GetDC(hwnd);
  HGLRC rc = nullptr;
  GLuint fbo = 0;
  void(APIENTRY* bind)(GLenum, GLuint) = nullptr;
  Target() {
    PIXELFORMATDESCRIPTOR p{};
    p.nSize = sizeof p;
    p.nVersion = 1;
    p.dwFlags = PFD_DRAW_TO_WINDOW | PFD_SUPPORT_OPENGL | PFD_DOUBLEBUFFER;
    p.cColorBits = 32;
    p.cDepthBits = 24;
    p.cStencilBits = 8;
    SetPixelFormat(dc, ChoosePixelFormat(dc, &p), &p);
    rc = wglCreateContext(dc);
    wglMakeCurrent(dc, rc);
    const auto gen = (void(APIENTRY*)(GLsizei, GLuint*))wglGetProcAddress("glGenFramebuffers");
    bind = (void(APIENTRY*)(GLenum, GLuint))wglGetProcAddress("glBindFramebuffer");
    const auto genR = (void(APIENTRY*)(GLsizei, GLuint*))wglGetProcAddress("glGenRenderbuffers");
    const auto bindR = (void(APIENTRY*)(GLenum, GLuint))wglGetProcAddress("glBindRenderbuffer");
    const auto store = (void(APIENTRY*)(GLenum, GLenum, GLsizei, GLsizei))wglGetProcAddress("glRenderbufferStorage");
    const auto attach = (void(APIENTRY*)(GLenum, GLenum, GLenum, GLuint))wglGetProcAddress("glFramebufferRenderbuffer");
    GLuint rb[2] = {};
    gen(1, &fbo);
    genR(2, rb);
    bind(FRAMEBUFFER, fbo);
    bindR(RENDERBUFFER, rb[0]);
    store(RENDERBUFFER, GL_RGBA8, W, H);
    attach(FRAMEBUFFER, COLOR0, RENDERBUFFER, rb[0]);
    bindR(RENDERBUFFER, rb[1]);
    store(RENDERBUFFER, D24S8, W, H);
    attach(FRAMEBUFFER, DEPTH_STENCIL, RENDERBUFFER, rb[1]);
  }
  ~Target() {
    wglMakeCurrent(nullptr, nullptr);
    wglDeleteContext(rc);
    DestroyWindow(hwnd);
  }
};

struct Picture {
  std::vector<unsigned char> bgr = std::vector<unsigned char>(W * H * 3);
  int covered = 0;                                // pixels that are not background (white), without the axes corner
  double centerX = 0;
  bool operator==(const Picture& o) const { return bgr == o.bgr; }
};

static Target* target = nullptr;

static Picture draw(PartViewer& v, const char* name) {
  target->bind(FRAMEBUFFER, target->fbo);
  v.render(W, H);
  target->bind(FRAMEBUFFER, target->fbo);
  Picture p;
  glPixelStorei(GL_PACK_ALIGNMENT, 1);
  glReadPixels(0, 0, W, H, 0x80E0 /*GL_BGR*/, GL_UNSIGNED_BYTE, p.bgr.data());
  for (int y = 0; y < H; ++y)
    for (int x = 0; x < W; ++x) {
      if (x > W - 130 && y < 130) continue;
      const unsigned char* c = &p.bgr[3 * (y * W + x)];
      if (c[0] < 250 || c[1] < 250 || c[2] < 250) ++p.covered, p.centerX += x;
    }
  if (p.covered) p.centerX /= p.covered;
  if (const char* folder = std::getenv("PARTVIEWER_SHOTS")) {
    BITMAPFILEHEADER f{0x4D42, DWORD(54 + p.bgr.size()), 0, 0, 54};
    BITMAPINFOHEADER i{sizeof i, W, H, 1, 24, BI_RGB, 0, 0, 0, 0, 0};
    std::ofstream os(std::filesystem::path(folder) / (std::string(name) + ".bmp"), std::ios::binary);
    os.write(reinterpret_cast<char*>(&f), sizeof f).write(reinterpret_cast<char*>(&i), sizeof i);
    os.write(reinterpret_cast<char*>(p.bgr.data()), std::streamsize(p.bgr.size()));
  }
  return p;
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
    PartViewer v;
    v.setColors({1, 1, 1}, {0.1, 0.1, 0.1});
    CHECK(draw(v, "empty").covered == 0);

    CHECK(v.show(brep).empty());
    const Picture first = draw(v, "part");
    CHECK(first.covered > W * H / 10 && first.covered < W * H * 9 / 10);
    CHECK(std::abs(first.centerX - W / 2) < 60);

    v.startRotation(400, 250);
    v.rotate(520, 200);
    const Picture turned = draw(v, "rotated");
    CHECK(!(turned == first) && turned.covered > W * H / 20);
    v.pan(100, 0);
    CHECK(std::abs(draw(v, "panned").centerX - turned.centerX - 100) < 15);        // follows the mouse
    v.zoom(400, 250, -4);
    CHECK(draw(v, "zoomed_out").covered < turned.covered * 3 / 4);
    CHECK(v.show(brep).empty());                                                   // same size: the camera stays
    CHECK(draw(v, "again").covered < turned.covered * 3 / 4);
    v.lookFromCorner();
    CHECK(std::abs(draw(v, "corner").covered - first.covered) < first.covered / 50);

    CHECK(v.show(obj).empty());
    CHECK(draw(v, "mesh").covered > W * H / 10);                                   // fitted to the new size

    CHECK(!v.show((dir / "bad.obj").generic_u8string()).empty());
    CHECK(!v.show((dir / "missing.brep").generic_u8string()).empty());
    CHECK(draw(v, "after_error").covered == 0);
    CHECK(v.show("").empty());
  }
  { PartViewer second; CHECK(second.show(brep).empty()); }                         // the first one cleaned up
  std::filesystem::remove_all(dir);
  std::cout << (failures ? "FAILED\n" : "all part viewer tests passed\n");
  return failures != 0;
} catch (const std::exception& e) {
  std::cerr << e.what() << "\n";
  return 1;
}
