#pragma once
// Unstructured mesh with named face sets for boundary conditions. Every element has its own type, so
// hexahedra, prisms, pyramids and tetrahedra can be mixed. Neighbours must share whole faces with the
// same nodes: a quadrilateral cannot meet triangles (use pyramids between), nor Tet4 meet Tet10.
#include <map>
#include <string>
#include <vector>

#include "element.h"
#include "types.h"

namespace fem3d {

// A boundary face: element e, local face index of that element.
struct Face {
  Index m_elem;
  int m_local;
};

// Geometry summary of a named face set (used for model descriptions given to the LLM).
struct FaceSetInfo {
  std::string m_name;
  std::string m_description;  // e.g. "outer face at z = 0.01, normal +z" or "surface of cut 'bolt_hole'"
  Index m_numFaces = 0;
  Real m_area = 0;
  Vec3 m_centroid = Vec3::Zero();
  Vec3 m_meanNormal = Vec3::Zero();  // area-weighted, not normalized: |m_meanNormal| < 1 means curved/mixed
};

class Mesh {
 public:
  std::vector<Vec3> m_nodes;
  std::vector<int> m_material;   // material id per element

  Index numNodes() const { return static_cast<Index>(m_nodes.size()); }
  Index numElems() const { return static_cast<Index>(m_typeOf.size()); }
  // Appends an element with type.numNodes() node ids; returns its id.
  Index addElement(const Element& type, const Index* nodeIds, int materialId = 0);

  const Element& elem(Index e) const { return *m_types[m_typeOf[e]]; }
  int nen(Index e) const { return static_cast<int>(m_offset[e + 1] - m_offset[e]); }
  const Index* elemNodes(Index e) const { return m_conn.data() + m_offset[e]; }
  Index connOffset(Index e) const { return m_offset[e]; }  // position of element e in the connectivity
  // Distinct element types, and the position of e's type in that list (for per-type tables).
  const std::vector<const Element*>& types() const { return m_types; }
  int typeIndex(Index e) const { return m_typeOf[e]; }
  void elementCoords(Index e, ElemCoords& Xe) const;

  // Faces that belong to one element only. Throws if neighbours do not match: a face shared by more
  // than two elements, a linear face against a quadratic one, or a quadrilateral against triangles.
  std::vector<Face> exteriorFaces() const;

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
  Real faceArea(const Face& face) const;
  Vec3 faceCenter(const Face& face) const;   // average of the face nodes
  Vec3 faceNormal(const Face& face) const;   // unit outward normal at the face center

 private:
  std::vector<Index> m_conn;              // node ids of all elements, one after another
  std::vector<Index> m_offset{0};         // element e owns m_conn[m_offset[e]] .. m_conn[m_offset[e + 1] - 1]
  std::vector<const Element*> m_types;
  std::vector<unsigned char> m_typeOf;    // per element: index into m_types

  std::string resolve(const std::string& name) const;
  std::map<std::string, std::vector<Face>> m_faceSets;
  std::map<std::string, std::string> m_descriptions;
  std::map<std::string, std::string> m_aliases;
};

}  // namespace fem3d
