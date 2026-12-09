#pragma once
// Unstructured mesh of a single element type, with named face sets for boundary conditions.
#include <map>
#include <string>
#include <vector>

#include "element.h"
#include "types.h"

namespace fem3d {

// A boundary face: element e, local face index of that element.
struct Face {
  Index elem;
  int local;
};

// Geometry summary of a named face set (used for model descriptions given to the LLM).
struct FaceSetInfo {
  std::string name;
  std::string description;   // e.g. "outer face at z = 0.01, normal +z" or "surface of cut 'bolt_hole'"
  Index numFaces = 0;
  Real area = 0;
  Vec3 centroid = Vec3::Zero();
  Vec3 meanNormal = Vec3::Zero();   // area-weighted, not normalized: |meanNormal| < 1 means curved/mixed
};

class Mesh {
 public:
  const Element* type = nullptr;
  std::vector<Vec3> nodes;
  std::vector<Index> conn;       // numElems * nen, element-major
  std::vector<int> material;     // material id per element

  Index numNodes() const { return static_cast<Index>(nodes.size()); }
  Index numElems() const { return type ? static_cast<Index>(conn.size()) / type->numNodes() : 0; }
  int nen() const { return type->numNodes(); }
  const Index* elemNodes(Index e) const { return conn.data() + static_cast<size_t>(e) * nen(); }
  void elementCoords(Index e, ElemCoords& Xe) const;

  // ---- named face sets ----
  void addFaceSet(const std::string& name, std::vector<Face> faces, const std::string& description);
  void addAlias(const std::string& alias, const std::string& target);
  bool hasFaceSet(const std::string& name) const;
  // Resolves aliases; throws with the list of available names if not found.
  const std::vector<Face>& faceSet(const std::string& name) const;
  std::vector<std::string> faceSetNames() const;   // canonical names (no aliases)
  std::vector<std::string> aliasesOf(const std::string& name) const;
  std::vector<Index> faceSetNodes(const std::string& name) const;   // sorted, unique
  FaceSetInfo faceSetInfo(const std::string& name) const;

  // Geometry of one face computed with the face quadrature rule.
  Real faceArea(const Face& f) const;
  Vec3 faceCenter(const Face& f) const;   // average of the face nodes
  Vec3 faceNormal(const Face& f) const;   // unit outward normal at the face center

 private:
  std::string resolve(const std::string& name) const;
  std::map<std::string, std::vector<Face>> faceSets_;
  std::map<std::string, std::string> descriptions_;
  std::map<std::string, std::string> aliases_;
};

}  // namespace fem3d
