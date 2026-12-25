#include "postprocess.h"

#include <fstream>
#include <stdexcept>

namespace fem3d {

MatX elementHeatFlux(const Problem& p, const VecX& T) {
  const Mesh& m = p.mesh;
  MatX q(m.numElems(), 3);
  ElemVec N, Te;
  ShapeGrad dN;
  ElemCoords Xe;
  for (Index e = 0; e < m.numElems(); ++e) {
    const Element& el = m.elem(e);
    const int nen = m.nen(e);
    m.elementCoords(e, Xe);
    Te.resize(nen);
    for (int a = 0; a < nen; ++a) Te[a] = T[m.elemNodes(e)[a]];
    el.shape(el.center(), N, dN);
    const Mat3 J = dN.transpose() * Xe;
    const ShapeGrad B = dN * J.inverse().transpose();
    const Vec3 g = B.transpose() * Te;
    const Real k = p.materials[m.material[e]].conductivity->value(N.dot(Te));
    q.row(e) = (-k * g).transpose();
  }
  return q;
}

VecX nodalCapacity(const Problem& p, const VecX& T) {
  const Mesh& m = p.mesh;
  VecX C = VecX::Zero(m.numNodes());
  ElemVec N, Te;
  ShapeGrad dN;
  ElemCoords Xe;
  for (Index e = 0; e < m.numElems(); ++e) {
    const Material& mat = p.materials[m.material[e]];
    if (!mat.specificHeat) throw std::invalid_argument("nodalCapacity: material '" + mat.name + "' has no specific heat");
    const Element& el = m.elem(e);
    const int nen = m.nen(e);
    m.elementCoords(e, Xe);
    Te.resize(nen);
    for (int a = 0; a < nen; ++a) Te[a] = T[m.elemNodes(e)[a]];
    const QuadRule& rule = el.volumeRule();
    for (int g = 0; g < rule.size(); ++g) {
      el.shape(rule.points[g], N, dN);
      const Real JxW = (dN.transpose() * Xe).determinant() * rule.weights[g];
      const Real rc = mat.density * mat.specificHeat->value(N.dot(Te));
      for (int a = 0; a < nen; ++a) C[m.elemNodes(e)[a]] += rc * N[a] * JxW;
    }
  }
  return C;
}

Real interpolateAt(const Mesh& m, const VecX& f, const Vec3& x) {
  ElemVec N;
  ShapeGrad dN;
  ElemCoords Xe;
  for (Index e = 0; e < m.numElems(); ++e) {
    const Element& el = m.elem(e);
    const int nen = m.nen(e);
    m.elementCoords(e, Xe);
    const Vec3 lo = Xe.colwise().minCoeff().transpose(), hi = Xe.colwise().maxCoeff().transpose();
    const Vec3 tol = 1e-9 * (hi - lo);
    if (((x - lo).array() < -tol.array()).any() || ((x - hi).array() > tol.array()).any()) continue;
    Vec3 xi = el.center();   // Newton inversion of the isoparametric map
    for (int it = 0; it < 20; ++it) {
      el.shape(xi, N, dN);
      const Vec3 r = Xe.transpose() * N - x;
      const Mat3 J = dN.transpose() * Xe;
      xi -= J.transpose().inverse() * r;   // d x / d xi = J^T
      if (r.norm() < 1e-14 * (hi - lo).norm()) break;
    }
    if (!el.inside(xi, 1e-8)) continue;
    el.shape(xi, N, dN);
    // Newton can stop at a wrong xi in a distorted element that does not hold x.
    if (!((Xe.transpose() * N - x).norm() <= 1e-9 * (hi - lo).norm())) continue;
    Real v = 0;
    for (int a = 0; a < nen; ++a) v += N[a] * f[m.elemNodes(e)[a]];
    return v;
  }
  throw std::invalid_argument("interpolateAt: point is outside the mesh");
}

void writeVtu(const std::string& path, const Mesh& m, const std::map<std::string, MatX>& pointFields,
              const std::map<std::string, MatX>& cellFields) {
  std::ofstream os(path);
  if (!os) throw std::runtime_error("writeVtu: cannot open '" + path + "'");
  os.precision(10);
  os << "<?xml version=\"1.0\"?>\n<VTKFile type=\"UnstructuredGrid\" version=\"0.1\" byte_order=\"LittleEndian\">\n"
     << "<UnstructuredGrid>\n<Piece NumberOfPoints=\"" << m.numNodes() << "\" NumberOfCells=\"" << m.numElems() << "\">\n";
  os << "<Points><DataArray type=\"Float64\" NumberOfComponents=\"3\" format=\"ascii\">\n";
  for (const Vec3& X : m.nodes) os << X[0] << ' ' << X[1] << ' ' << X[2] << '\n';
  os << "</DataArray></Points>\n<Cells>\n<DataArray type=\"Int32\" Name=\"connectivity\" format=\"ascii\">\n";
  for (Index e = 0; e < m.numElems(); ++e) {
    for (int a = 0; a < m.nen(e); ++a) os << m.elemNodes(e)[a] << ' ';
    os << '\n';
  }
  os << "</DataArray>\n<DataArray type=\"Int32\" Name=\"offsets\" format=\"ascii\">\n";
  for (Index e = 1; e <= m.numElems(); ++e) os << m.connOffset(e) << '\n';
  os << "</DataArray>\n<DataArray type=\"UInt8\" Name=\"types\" format=\"ascii\">\n";
  for (Index e = 0; e < m.numElems(); ++e) os << m.elem(e).vtkCellType() << '\n';
  os << "</DataArray>\n</Cells>\n";
  auto writeFields = [&](const char* tag, const std::map<std::string, MatX>& fields, Index rows) {
    os << '<' << tag << ">\n";
    for (const auto& [name, F] : fields) {
      if (F.rows() != rows) throw std::invalid_argument("writeVtu: field '" + name + "' has the wrong number of rows");
      os << "<DataArray type=\"Float64\" Name=\"" << name << "\" NumberOfComponents=\"" << F.cols() << "\" format=\"ascii\">\n";
      for (Index i = 0; i < F.rows(); ++i) {
        for (Index c = 0; c < F.cols(); ++c) os << F(i, c) << ' ';
        os << '\n';
      }
      os << "</DataArray>\n";
    }
    os << "</" << tag << ">\n";
  };
  writeFields("PointData", pointFields, m.numNodes());
  writeFields("CellData", cellFields, m.numElems());
  os << "</Piece>\n</UnstructuredGrid>\n</VTKFile>\n";
}

}  // namespace fem3d
