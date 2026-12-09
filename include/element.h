#pragma once
// Abstract reference element: shape functions, their reference derivatives, the quadrature rule
// used for volume integrals, and the face topology used for boundary integrals.
// Assembly and kernels only talk to this interface, so new element types (Tet4, Hex20, ...)
// plug in without changes elsewhere.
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

  // Faces: local node ids of face f, ordered so that cross(dx/ds, dx/dt) points outward.
  virtual int numFaces() const = 0;
  virtual const std::vector<int>& faceNodes(int f) const = 0;
  // Face shape functions in face coordinates (s, t) and their derivatives (nfn x 2).
  virtual void faceShape(int f, const Vec2& st, ElemVec& N, FaceGrad& dN) const = 0;
  virtual const QuadRule& faceRule(int f) const = 0;
};

}  // namespace fem3d
