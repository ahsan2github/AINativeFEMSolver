// Before OCCT, which would include windows.h without the drawing functions.
#define WIN32_LEAN_AND_MEAN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <GL/gl.h>

#include "partviewer/part_viewer.h"

#include <cmath>
#include <filesystem>
#include <fstream>
#include <stdexcept>

#include <AIS_InteractiveContext.hxx>
#include <AIS_InteractiveObject.hxx>
#include <AIS_Shape.hxx>
#include <Aspect_DisplayConnection.hxx>
#include <Aspect_NeutralWindow.hxx>
#include <BRepBndLib.hxx>
#include <BRepTools.hxx>
#include <BRep_Builder.hxx>
#include <Bnd_Box.hxx>
#include <Graphic3d_ArrayOfSegments.hxx>
#include <Graphic3d_ArrayOfTriangles.hxx>
#include <Graphic3d_AspectFillArea3d.hxx>
#include <Graphic3d_AspectLine3d.hxx>
#include <Graphic3d_CLight.hxx>
#include <OpenGl_Context.hxx>
#include <OpenGl_FrameBuffer.hxx>
#include <OpenGl_GraphicDriver.hxx>
#include <OpenGl_View.hxx>
#include <OpenGl_Window.hxx>
#include <Prs3d_LineAspect.hxx>
#include <Prs3d_Presentation.hxx>
#include <Prs3d_ShadingAspect.hxx>
#include <SelectMgr_Selection.hxx>
#include <Standard_Failure.hxx>
#include <TopoDS_Shape.hxx>
#include <V3d_View.hxx>
#include <V3d_Viewer.hxx>

#include "surface_mesh.h"

namespace partviewer {
namespace {

const Quantity_Color kPart(0.36, 0.55, 0.75, Quantity_TOC_sRGB);
constexpr V3d_TypeOfOrientation kCorner = V3d_XposYnegZpos;   // front, right and top are visible

Quantity_Color toOcct(const Color& color) { return Quantity_Color(color.m_r, color.m_g, color.m_b, Quantity_TOC_sRGB); }

gp_Pnt point(const SurfaceMesh& mesh, int i) { return gp_Pnt(mesh.m_points[i][0], mesh.m_points[i][1], mesh.m_points[i][2]); }

// The polygons of a mesh with their edges: flat shading, so that every element face can be seen.
class MeshObject : public AIS_InteractiveObject {
  DEFINE_STANDARD_RTTI_INLINE(MeshObject, AIS_InteractiveObject)
public:
  explicit MeshObject(SurfaceMesh mesh) : m_mesh(std::move(mesh)) {
    occ::handle<Prs3d_ShadingAspect> shading = new Prs3d_ShadingAspect();
    shading->SetMaterial(Graphic3d_NameOfMaterial_Plastified);
    shading->SetColor(kPart);
    myDrawer->SetShadingAspect(shading);
  }
  bool AcceptDisplayMode(const int mode) const override { return mode == 0; }

private:
  void Compute(const occ::handle<PrsMgr_PresentationManager>&, const occ::handle<Prs3d_Presentation>& prs, const int) override {
    int corners = 0, triangles = 0;
    for (const auto& face : m_mesh.m_faces) {
      corners += int(face.size());
      triangles += int(face.size()) - 2;
    }
    if (triangles == 0) return;
    occ::handle<Graphic3d_ArrayOfTriangles> area = new Graphic3d_ArrayOfTriangles(corners, 3 * triangles, true);
    occ::handle<Graphic3d_ArrayOfSegments> lines = new Graphic3d_ArrayOfSegments(corners, 2 * corners);
    int first = 1;
    for (const auto& face : m_mesh.m_faces) {
      const int count = int(face.size());
      gp_XYZ normal(0, 0, 0);                     // Newell: works for any polygon
      for (int a = 0; a < count; ++a) normal += point(m_mesh, face[a]).XYZ().Crossed(point(m_mesh, face[(a + 1) % count]).XYZ());
      const gp_Dir direction = normal.Modulus() > 1e-30 ? gp_Dir(normal) : gp_Dir(0, 0, 1);
      for (int a = 0; a < count; ++a) {
        area->AddVertex(point(m_mesh, face[a]), direction);
        lines->AddVertex(point(m_mesh, face[a]));
        lines->AddEdges(first + a, first + (a + 1) % count);
      }
      for (int a = 2; a < count; ++a) area->AddTriangleEdges(first, first + a - 1, first + a);
      first += count;
    }
    occ::handle<Graphic3d_Group> group = prs->NewGroup();
    group->SetGroupPrimitivesAspect(myDrawer->ShadingAspect()->Aspect());
    group->AddPrimitiveArray(area);
    group = prs->NewGroup();
    group->SetGroupPrimitivesAspect(myDrawer->FaceBoundaryAspect()->Aspect());
    group->AddPrimitiveArray(lines);
  }
  void ComputeSelection(const occ::handle<SelectMgr_Selection>&, const int) override {}

  SurfaceMesh m_mesh;
};

bool sameSize(const Bnd_Box& first, const Bnd_Box& second) {
  if (first.IsVoid() || second.IsVoid()) return first.IsVoid() == second.IsVoid();
  const double tolerance = 1e-3 * std::sqrt(second.SquareExtent());
  return first.CornerMin().Distance(second.CornerMin()) < tolerance && first.CornerMax().Distance(second.CornerMax()) < tolerance;
}

}  // namespace

struct PartViewer::Impl {
  occ::handle<OpenGl_Context> m_gl;
  occ::handle<Aspect_NeutralWindow> m_window;
  occ::handle<V3d_Viewer> m_viewer;
  occ::handle<V3d_View> m_view;
  occ::handle<AIS_InteractiveContext> m_context;
  occ::handle<AIS_InteractiveObject> m_object;
  Bnd_Box m_box;
  Color m_edges{0.1, 0.1, 0.1};
  bool m_fitNext = false;

  void applyEdges() {
    if (m_object.IsNull()) return;
    m_object->Attributes()->SetFaceBoundaryDraw(true);
    m_object->Attributes()->SetFaceBoundaryAspect(new Prs3d_LineAspect(toOcct(m_edges), Aspect_TOL_SOLID, 1.0));
  }

  occ::handle<AIS_InteractiveObject> load(const std::string& path, Bnd_Box& size) const {
    const std::filesystem::path file = std::filesystem::u8path(path);
    std::ifstream in(file, std::ios::binary);
    if (!in) throw std::runtime_error("cannot open '" + path + "'");
    if (file.extension() == ".brep") {
      TopoDS_Shape shape;
      BRepTools::Read(shape, in, BRep_Builder());
      if (shape.IsNull()) throw std::runtime_error("'" + path + "' is not a valid BREP file");
      BRepBndLib::Add(shape, size);
      occ::handle<AIS_Shape> solid = new AIS_Shape(shape);
      solid->SetMaterial(Graphic3d_NameOfMaterial_Plastified);
      solid->SetColor(kPart);
      return solid;
    }
    SurfaceMesh mesh = readObj(in);
    if (mesh.m_faces.empty()) throw std::runtime_error("'" + path + "' contains no faces");
    for (int i = 0; i < int(mesh.m_points.size()); ++i) size.Add(point(mesh, i));
    return new MeshObject(std::move(mesh));
  }
};

PartViewer::PartViewer() : m_impl(std::make_unique<Impl>()) {
  occ::handle<OpenGl_Context> current = new OpenGl_Context();
  if (!current->Init()) throw std::runtime_error("OCCT cannot use this OpenGL context");

  occ::handle<OpenGl_GraphicDriver> driver = new OpenGl_GraphicDriver(new Aspect_DisplayConnection(), false);
  driver->ChangeOptions().buffersNoSwap = true;            // the owner of the context presents the picture
  driver->ChangeOptions().buffersOpaqueAlpha = true;
  driver->ChangeOptions().useSystemBuffer = false;
  driver->ChangeOptions().sRGBDisable = true;              // the framebuffer takes sRGB values as they are
  if (!driver->InitContext()) throw std::runtime_error("OCCT cannot start its OpenGL driver");

  m_impl->m_viewer = new V3d_Viewer(driver);
  // The lamp moves with the camera but shines from the upper left, so that the sides of a box differ in brightness.
  occ::handle<Graphic3d_CLight> lamp = new Graphic3d_CLight(Graphic3d_TypeOfLightSource_Directional);
  lamp->SetHeadlight(true);
  lamp->SetDirection(0.45, -0.75, -1.0);
  occ::handle<Graphic3d_CLight> ambient = new Graphic3d_CLight(Graphic3d_TypeOfLightSource_Ambient);
  for (const auto& light : {lamp, ambient}) {
    m_impl->m_viewer->AddLight(light);
    m_impl->m_viewer->SetLightOn(light);
  }
  m_impl->m_context = new AIS_InteractiveContext(m_impl->m_viewer);
  m_impl->m_context->SetDisplayMode(AIS_Shaded, false);

  m_impl->m_window = new Aspect_NeutralWindow();
  m_impl->m_window->SetVirtual(true);
  m_impl->m_window->SetNativeHandle(reinterpret_cast<Aspect_Drawable>(WindowFromDC(wglGetCurrentDC())));
  m_impl->m_window->SetSize(64, 64);
  m_impl->m_view = m_impl->m_viewer->CreateView();
  m_impl->m_view->SetImmediateUpdate(false);
  m_impl->m_view->ChangeRenderingParams().NbMsaaSamples = 4;
  m_impl->m_view->SetWindow(m_impl->m_window, current->RenderingContext());
  // The view has made its own object for the same context; the framebuffer must be set there.
  m_impl->m_gl = occ::down_cast<OpenGl_View>(m_impl->m_view->View())->GlWindow()->GetGlContext();
  m_impl->m_view->SetProj(kCorner);
}

PartViewer::~PartViewer() {
  if (!m_impl->m_object.IsNull()) m_impl->m_context->Remove(m_impl->m_object, false);
  m_impl->m_object.Nullify();
  m_impl->m_context.Nullify();
  m_impl->m_view->Remove();
  m_impl->m_view.Nullify();
  m_impl->m_viewer.Nullify();
}

std::string PartViewer::show(const std::string& path) {
  occ::handle<AIS_InteractiveObject> next;
  Bnd_Box size;
  std::string error;
  try {
    if (!path.empty()) next = m_impl->load(path, size);
  } catch (const Standard_Failure& exception) {
    error = std::string("OCCT: ") + exception.what();
    next.Nullify();
  } catch (const std::exception& exception) {
    error = exception.what();
    next.Nullify();
  }
  if (!m_impl->m_object.IsNull()) m_impl->m_context->Remove(m_impl->m_object, false);
  m_impl->m_object = next;
  if (!next.IsNull()) {
    m_impl->applyEdges();
    m_impl->m_context->Display(next, AIS_Shaded, -1, false);
    if (!sameSize(m_impl->m_box, size)) m_impl->m_fitNext = true;
    m_impl->m_box = size;
  }
  m_impl->m_view->Invalidate();
  return error;
}

void PartViewer::setColors(Color background, Color edges) {
  m_impl->m_view->SetBackgroundColor(toOcct(background));
  m_impl->m_view->TriedronDisplay(Aspect_TOTP_RIGHT_LOWER, toOcct(edges), 0.08, V3d_ZBUFFER);
  m_impl->m_edges = edges;
  if (!m_impl->m_object.IsNull()) {
    m_impl->applyEdges();
    m_impl->m_context->Redisplay(m_impl->m_object, false);
  }
  m_impl->m_view->Invalidate();
}

void PartViewer::render(int width, int height) {
  if (width < 2 || height < 2) return;
  glDisable(GL_SCISSOR_TEST);
  glViewport(0, 0, width, height);                // InitWrapper takes the size from here
  occ::handle<OpenGl_FrameBuffer> target = m_impl->m_gl->DefaultFrameBuffer();
  if (target.IsNull()) {
    target = new OpenGl_FrameBuffer();
    m_impl->m_gl->SetDefaultFrameBuffer(target);
  }
  if (!target->InitWrapper(m_impl->m_gl)) throw std::runtime_error("OCCT cannot draw into this framebuffer");

  int windowWidth = 0, windowHeight = 0;
  m_impl->m_window->Size(windowWidth, windowHeight);
  if (windowWidth != width || windowHeight != height) {
    m_impl->m_window->SetSize(width, height);
    m_impl->m_view->MustBeResized();
  }
  if (m_impl->m_fitNext) {
    m_impl->m_fitNext = false;
    fit();
  }
  m_impl->m_view->Invalidate();
  m_impl->m_view->Redraw();
}

void PartViewer::startRotation(int x, int y) { m_impl->m_view->StartRotation(x, y); }
void PartViewer::rotate(int x, int y) { m_impl->m_view->Rotation(x, y); }
void PartViewer::pan(int dx, int dy) { m_impl->m_view->Pan(dx, -dy); }

void PartViewer::zoom(int x, int y, double steps) {
  // The distance the mouse would have been dragged; OCCT zooms by 1 % per pixel.
  m_impl->m_view->StartZoomAtPoint(x, y);
  m_impl->m_view->ZoomAtPoint(0, 0, int(std::lround(15 * steps)), 0);
}

void PartViewer::fit() {
  if (m_impl->m_box.IsVoid()) return;
  m_impl->m_view->FitAll(m_impl->m_box, 0.15, false);
  m_impl->m_view->ZFitAll();
}

void PartViewer::lookFromCorner() {
  m_impl->m_view->SetProj(kCorner);
  fit();
}

}  // namespace partviewer
