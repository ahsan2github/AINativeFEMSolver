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

Quantity_Color toOcct(const Color& color) { return Quantity_Color(color.r, color.g, color.b, Quantity_TOC_sRGB); }

gp_Pnt point(const SurfaceMesh& mesh, int i) { return gp_Pnt(mesh.points[i][0], mesh.points[i][1], mesh.points[i][2]); }

// The polygons of a mesh with their edges: flat shading, so that every element face can be seen.
class MeshObject : public AIS_InteractiveObject {
  DEFINE_STANDARD_RTTI_INLINE(MeshObject, AIS_InteractiveObject)
public:
  explicit MeshObject(SurfaceMesh mesh) : mesh_(std::move(mesh)) {
    occ::handle<Prs3d_ShadingAspect> shading = new Prs3d_ShadingAspect();
    shading->SetMaterial(Graphic3d_NameOfMaterial_Plastified);
    shading->SetColor(kPart);
    myDrawer->SetShadingAspect(shading);
  }
  bool AcceptDisplayMode(const int mode) const override { return mode == 0; }

private:
  void Compute(const occ::handle<PrsMgr_PresentationManager>&, const occ::handle<Prs3d_Presentation>& prs, const int) override {
    int corners = 0, triangles = 0;
    for (const auto& face : mesh_.faces) {
      corners += int(face.size());
      triangles += int(face.size()) - 2;
    }
    if (triangles == 0) return;
    occ::handle<Graphic3d_ArrayOfTriangles> area = new Graphic3d_ArrayOfTriangles(corners, 3 * triangles, true);
    occ::handle<Graphic3d_ArrayOfSegments> lines = new Graphic3d_ArrayOfSegments(corners, 2 * corners);
    int first = 1;
    for (const auto& face : mesh_.faces) {
      const int count = int(face.size());
      gp_XYZ normal(0, 0, 0);                     // Newell: works for any polygon
      for (int a = 0; a < count; ++a) normal += point(mesh_, face[a]).XYZ().Crossed(point(mesh_, face[(a + 1) % count]).XYZ());
      const gp_Dir direction = normal.Modulus() > 1e-30 ? gp_Dir(normal) : gp_Dir(0, 0, 1);
      for (int a = 0; a < count; ++a) {
        area->AddVertex(point(mesh_, face[a]), direction);
        lines->AddVertex(point(mesh_, face[a]));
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

  SurfaceMesh mesh_;
};

bool sameSize(const Bnd_Box& first, const Bnd_Box& second) {
  if (first.IsVoid() || second.IsVoid()) return first.IsVoid() == second.IsVoid();
  const double tolerance = 1e-3 * std::sqrt(second.SquareExtent());
  return first.CornerMin().Distance(second.CornerMin()) < tolerance && first.CornerMax().Distance(second.CornerMax()) < tolerance;
}

}  // namespace

struct PartViewer::Impl {
  occ::handle<OpenGl_Context> gl;
  occ::handle<Aspect_NeutralWindow> window;
  occ::handle<V3d_Viewer> viewer;
  occ::handle<V3d_View> view;
  occ::handle<AIS_InteractiveContext> context;
  occ::handle<AIS_InteractiveObject> object;
  Bnd_Box box;
  Color edges{0.1, 0.1, 0.1};
  bool fitNext = false;

  void applyEdges() {
    if (object.IsNull()) return;
    object->Attributes()->SetFaceBoundaryDraw(true);
    object->Attributes()->SetFaceBoundaryAspect(new Prs3d_LineAspect(toOcct(edges), Aspect_TOL_SOLID, 1.0));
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
    if (mesh.faces.empty()) throw std::runtime_error("'" + path + "' contains no faces");
    for (int i = 0; i < int(mesh.points.size()); ++i) size.Add(point(mesh, i));
    return new MeshObject(std::move(mesh));
  }
};

PartViewer::PartViewer() : impl_(std::make_unique<Impl>()) {
  occ::handle<OpenGl_Context> current = new OpenGl_Context();
  if (!current->Init()) throw std::runtime_error("OCCT cannot use this OpenGL context");

  occ::handle<OpenGl_GraphicDriver> driver = new OpenGl_GraphicDriver(new Aspect_DisplayConnection(), false);
  driver->ChangeOptions().buffersNoSwap = true;            // the owner of the context presents the picture
  driver->ChangeOptions().buffersOpaqueAlpha = true;
  driver->ChangeOptions().useSystemBuffer = false;
  driver->ChangeOptions().sRGBDisable = true;              // the framebuffer takes sRGB values as they are
  if (!driver->InitContext()) throw std::runtime_error("OCCT cannot start its OpenGL driver");

  impl_->viewer = new V3d_Viewer(driver);
  // The lamp moves with the camera but shines from the upper left, so that the sides of a box differ in brightness.
  occ::handle<Graphic3d_CLight> lamp = new Graphic3d_CLight(Graphic3d_TypeOfLightSource_Directional);
  lamp->SetHeadlight(true);
  lamp->SetDirection(0.45, -0.75, -1.0);
  occ::handle<Graphic3d_CLight> ambient = new Graphic3d_CLight(Graphic3d_TypeOfLightSource_Ambient);
  for (const auto& light : {lamp, ambient}) {
    impl_->viewer->AddLight(light);
    impl_->viewer->SetLightOn(light);
  }
  impl_->context = new AIS_InteractiveContext(impl_->viewer);
  impl_->context->SetDisplayMode(AIS_Shaded, false);

  impl_->window = new Aspect_NeutralWindow();
  impl_->window->SetVirtual(true);
  impl_->window->SetNativeHandle(reinterpret_cast<Aspect_Drawable>(WindowFromDC(wglGetCurrentDC())));
  impl_->window->SetSize(64, 64);
  impl_->view = impl_->viewer->CreateView();
  impl_->view->SetImmediateUpdate(false);
  impl_->view->ChangeRenderingParams().NbMsaaSamples = 4;
  impl_->view->SetWindow(impl_->window, current->RenderingContext());
  // The view has made its own object for the same context; the framebuffer must be set there.
  impl_->gl = occ::down_cast<OpenGl_View>(impl_->view->View())->GlWindow()->GetGlContext();
  impl_->view->SetProj(kCorner);
}

PartViewer::~PartViewer() {
  if (!impl_->object.IsNull()) impl_->context->Remove(impl_->object, false);
  impl_->object.Nullify();
  impl_->context.Nullify();
  impl_->view->Remove();
  impl_->view.Nullify();
  impl_->viewer.Nullify();
}

std::string PartViewer::show(const std::string& path) {
  occ::handle<AIS_InteractiveObject> next;
  Bnd_Box size;
  std::string error;
  try {
    if (!path.empty()) next = impl_->load(path, size);
  } catch (const Standard_Failure& exception) {
    error = std::string("OCCT: ") + exception.what();
    next.Nullify();
  } catch (const std::exception& exception) {
    error = exception.what();
    next.Nullify();
  }
  if (!impl_->object.IsNull()) impl_->context->Remove(impl_->object, false);
  impl_->object = next;
  if (!next.IsNull()) {
    impl_->applyEdges();
    impl_->context->Display(next, AIS_Shaded, -1, false);
    if (!sameSize(impl_->box, size)) impl_->fitNext = true;
    impl_->box = size;
  }
  impl_->view->Invalidate();
  return error;
}

void PartViewer::setColors(Color background, Color edges) {
  impl_->view->SetBackgroundColor(toOcct(background));
  impl_->view->TriedronDisplay(Aspect_TOTP_RIGHT_LOWER, toOcct(edges), 0.08, V3d_ZBUFFER);
  impl_->edges = edges;
  if (!impl_->object.IsNull()) {
    impl_->applyEdges();
    impl_->context->Redisplay(impl_->object, false);
  }
  impl_->view->Invalidate();
}

void PartViewer::render(int width, int height) {
  if (width < 2 || height < 2) return;
  glDisable(GL_SCISSOR_TEST);
  glViewport(0, 0, width, height);                // InitWrapper takes the size from here
  occ::handle<OpenGl_FrameBuffer> target = impl_->gl->DefaultFrameBuffer();
  if (target.IsNull()) {
    target = new OpenGl_FrameBuffer();
    impl_->gl->SetDefaultFrameBuffer(target);
  }
  if (!target->InitWrapper(impl_->gl)) throw std::runtime_error("OCCT cannot draw into this framebuffer");

  int windowWidth = 0, windowHeight = 0;
  impl_->window->Size(windowWidth, windowHeight);
  if (windowWidth != width || windowHeight != height) {
    impl_->window->SetSize(width, height);
    impl_->view->MustBeResized();
  }
  if (impl_->fitNext) {
    impl_->fitNext = false;
    fit();
  }
  impl_->view->Invalidate();
  impl_->view->Redraw();
}

void PartViewer::startRotation(int x, int y) { impl_->view->StartRotation(x, y); }
void PartViewer::rotate(int x, int y) { impl_->view->Rotation(x, y); }
void PartViewer::pan(int dx, int dy) { impl_->view->Pan(dx, -dy); }

void PartViewer::zoom(int x, int y, double steps) {
  // The distance the mouse would have been dragged; OCCT zooms by 1 % per pixel.
  impl_->view->StartZoomAtPoint(x, y);
  impl_->view->ZoomAtPoint(0, 0, int(std::lround(15 * steps)), 0);
}

void PartViewer::fit() {
  if (impl_->box.IsVoid()) return;
  impl_->view->FitAll(impl_->box, 0.15, false);
  impl_->view->ZFitAll();
}

void PartViewer::lookFromCorner() {
  impl_->view->SetProj(kCorner);
  fit();
}

}  // namespace partviewer
