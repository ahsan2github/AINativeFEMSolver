#include "postprocess.h"

#include <filesystem>
#include <fstream>
#include <stdexcept>

namespace fem3d {

MatX elementHeatFlux(const Problem& problem, const VecX& T) {
  const Mesh& mesh = problem.m_mesh;
  MatX q(mesh.numElems(), 3);
  ElemVec N, Te;
  ShapeGrad dN;
  ElemCoords Xe;
  for (Index e = 0; e < mesh.numElems(); ++e) {
    const Element& el = mesh.elem(e);
    const int nen = mesh.nen(e);
    mesh.elementCoords(e, Xe);
    Te.resize(nen);
    for (int a = 0; a < nen; ++a) Te[a] = T[mesh.elemNodes(e)[a]];
    el.shape(el.center(), N, dN);
    const Mat3 J = dN.transpose() * Xe;
    const ShapeGrad B = dN * J.inverse().transpose();
    const Vec3 g = B.transpose() * Te;
    const Real k = problem.m_materials[mesh.m_material[e]].m_conductivity->value(N.dot(Te));
    q.row(e) = (-k * g).transpose();
  }
  return q;
}

VecX nodalCapacity(const Problem& problem, const VecX& T) {
  const Mesh& mesh = problem.m_mesh;
  VecX C = VecX::Zero(mesh.numNodes());
  ElemVec N, Te;
  ShapeGrad dN;
  ElemCoords Xe;
  for (Index e = 0; e < mesh.numElems(); ++e) {
    const Material& mat = problem.m_materials[mesh.m_material[e]];
    if (!mat.m_specificHeat) throw std::invalid_argument("nodalCapacity: material '" + mat.m_name + "' has no specific heat");
    const Element& el = mesh.elem(e);
    const int nen = mesh.nen(e);
    mesh.elementCoords(e, Xe);
    Te.resize(nen);
    for (int a = 0; a < nen; ++a) Te[a] = T[mesh.elemNodes(e)[a]];
    const QuadRule& rule = el.volumeRule();
    for (int g = 0; g < rule.size(); ++g) {
      el.shape(rule.m_points[g], N, dN);
      const Real JxW = (dN.transpose() * Xe).determinant() * rule.m_weights[g];
      const Real rc = mat.m_density * mat.m_specificHeat->value(N.dot(Te));
      for (int a = 0; a < nen; ++a) C[mesh.elemNodes(e)[a]] += rc * N[a] * JxW;
    }
  }
  return C;
}

Real interpolateAt(const Mesh& mesh, const VecX& f, const Vec3& x) {
  ElemVec N;
  ShapeGrad dN;
  ElemCoords Xe;
  for (Index e = 0; e < mesh.numElems(); ++e) {
    const Element& el = mesh.elem(e);
    const int nen = mesh.nen(e);
    mesh.elementCoords(e, Xe);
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
    for (int a = 0; a < nen; ++a) v += N[a] * f[mesh.elemNodes(e)[a]];
    return v;
  }
  throw std::invalid_argument("interpolateAt: point is outside the mesh");
}

void writeVtu(const std::string& path, const Mesh& mesh, const std::map<std::string, MatX>& pointFields,
              const std::map<std::string, MatX>& cellFields) {
  std::ofstream os(std::filesystem::u8path(path));
  if (!os) throw std::runtime_error("writeVtu: cannot open '" + path + "'");
  os.precision(10);
  os << "<?xml version=\"1.0\"?>\n<VTKFile type=\"UnstructuredGrid\" version=\"0.1\" byte_order=\"LittleEndian\">\n"
     << "<UnstructuredGrid>\n<Piece NumberOfPoints=\"" << mesh.numNodes() << "\" NumberOfCells=\"" << mesh.numElems() << "\">\n";
  os << "<Points><DataArray type=\"Float64\" NumberOfComponents=\"3\" format=\"ascii\">\n";
  for (const Vec3& X : mesh.m_nodes) os << X[0] << ' ' << X[1] << ' ' << X[2] << '\n';
  os << "</DataArray></Points>\n<Cells>\n<DataArray type=\"Int32\" Name=\"connectivity\" format=\"ascii\">\n";
  for (Index e = 0; e < mesh.numElems(); ++e) {
    for (int a = 0; a < mesh.nen(e); ++a) os << mesh.elemNodes(e)[a] << ' ';
    os << '\n';
  }
  os << "</DataArray>\n<DataArray type=\"Int32\" Name=\"offsets\" format=\"ascii\">\n";
  for (Index e = 1; e <= mesh.numElems(); ++e) os << mesh.connOffset(e) << '\n';
  os << "</DataArray>\n<DataArray type=\"UInt8\" Name=\"types\" format=\"ascii\">\n";
  for (Index e = 0; e < mesh.numElems(); ++e) os << mesh.elem(e).vtkCellType() << '\n';
  os << "</DataArray>\n</Cells>\n";
  auto writeFields = [&](const char* tag, const std::map<std::string, MatX>& fields, Index rows) {
    os << '<' << tag << ">\n";
    for (const auto& [name, values] : fields) {
      if (values.rows() != rows) throw std::invalid_argument("writeVtu: field '" + name + "' has the wrong number of rows");
      os << "<DataArray type=\"Float64\" Name=\"" << name << "\" NumberOfComponents=\"" << values.cols() << "\" format=\"ascii\">\n";
      for (Index i = 0; i < values.rows(); ++i) {
        for (Index c = 0; c < values.cols(); ++c) os << values(i, c) << ' ';
        os << '\n';
      }
      os << "</DataArray>\n";
    }
    os << "</" << tag << ">\n";
  };
  writeFields("PointData", pointFields, mesh.numNodes());
  writeFields("CellData", cellFields, mesh.numElems());
  os << "</Piece>\n</UnstructuredGrid>\n</VTKFile>\n";
}

}  // namespace fem3d
