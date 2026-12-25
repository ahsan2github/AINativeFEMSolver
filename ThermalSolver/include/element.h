#pragma once
// Abstract reference element: shape functions, their reference derivatives, the quadrature rule
// used for volume integrals, and the face topology used for boundary integrals.
// Assembly, kernels and post-processing only talk to this interface, and a mesh may mix types, so a
// new element type is a new subclass (plus kMaxNen in types.h if it has more nodes).
#include <vector>

#include "quadrature.h"
#include "types.h"

namespace fem3d {

class Element {
 public:
  virtual ~Element() = default;

  virtual const char* name() const = 0;
  virtual int numNodes() const = 0;
  virtual int vtkCellType() const = 0;

  // Shape functions N (nen) and reference derivatives dN (nen x 3, column i = d/dxi_i) at xi.
  virtual void shape(const Vec3& xi, ElemVec& N, ShapeGrad& dN) const = 0;
  // Volume quadrature rule used for this element type.
  virtual const QuadRule& volumeRule() const = 0;
  // The reference cell: its centroid, and whether xi lies in it (within tol).
  virtual Vec3 center() const = 0;
  virtual bool inside(const Vec3& xi, Real tol) const = 0;
  // Whether row sums of the capacity matrix are positive, so that it can be lumped that way.
  virtual bool rowSumLumpingOk() const { return true; }

  // Faces: local node ids of face f, ordered so that cross(dx/ds, dx/dt) points outward.
  // Corner nodes come first, then midsides. Faces of one element may differ (prism, pyramid).
  virtual int numFaces() const = 0;
  virtual int faceCorners(int f) const = 0;   // 3: triangle, 4: quadrilateral
  virtual const std::vector<int>& faceNodes(int f) const = 0;
  // Face shape functions in face coordinates (s, t) and their derivatives (nfn x 2).
  virtual void faceShape(int f, const Vec2& st, ElemVec& N, FaceGrad& dN) const = 0;
  virtual const QuadRule& faceRule(int f) const = 0;
  Vec2 faceCenter(int f) const { return faceCorners(f) == 3 ? Vec2(1.0 / 3, 1.0 / 3) : Vec2(0, 0); }
};

}  // namespace fem3d
