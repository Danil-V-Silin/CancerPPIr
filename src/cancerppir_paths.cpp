// One unweighted Brandes traversal per source for betweenness, stress,
// closeness, harmonic centrality and three largest-component distances.
#define R_NO_REMAP
#include <Rinternals.h>
#include <R_ext/Rdynload.h>
#include <R_ext/Visibility.h>

#include <algorithm>
#include <vector>

namespace {

// Beyond this point a double can silently lose integer path counts.
constexpr double max_count = 9007199254740991.0;

bool calculate(int n, int m, const int* edges, const int* in_lcc,
               double* betweenness, double* closeness, double* harmonic,
               double* stress, double* summary) {
  // R supplies a two-column matrix of one-based vertex indices.
  std::vector<int> offset(n + 1), neighbours(2 * m);
  for (int i = 0; i < 2 * m; ++i) {
    if (edges[i] < 1 || edges[i] > n) return false;
    ++offset[edges[i]];
  }
  for (int i = 0; i < n; ++i) offset[i + 1] += offset[i];
  auto next = offset;
  for (int j = 0; j < m; ++j) {
    const int u = edges[j] - 1, v = edges[m + j] - 1;
    neighbours[next[u]++] = v;
    neighbours[next[v]++] = u;
  }
  // Match igraph's neighbour order, independently of the input edge order.
  for (int i = 0; i < n; ++i) {
    std::sort(neighbours.begin() + offset[i], neighbours.begin() + offset[i + 1]);
  }

  std::vector<int> distance(n, -1), queue(n);
  std::vector<double> paths(n), dependency(n), suffixes(n);
  int diameter = 0, radius = n, size = 0;
  double total = 0;
  std::fill_n(betweenness, n, 0.0);
  std::fill_n(stress, n, 0.0);

  for (int source = 0; source < n; ++source) {
    queue[0] = source;
    distance[source] = 0;
    paths[source] = 1;
    int end = 1;
    double sum = 0, inverse_sum = 0;
    for (int j = 0; j < end; ++j) {
      const int u = queue[j], step = distance[u] + 1;
      if (paths[u] > max_count) return false;
      for (int k = offset[u]; k < offset[u + 1]; ++k) {
        const int v = neighbours[k];
        if (distance[v] < 0) {
          distance[v] = step;
          queue[end++] = v;
          sum += step;
          inverse_sum += 1.0 / step;
          paths[v] = dependency[v] = suffixes[v] = 0;
        }
        if (distance[v] == step) paths[v] += paths[u];
      }
    }
    closeness[source] = sum == 0 ? NA_REAL : (end - 1) / sum;
    harmonic[source] = inverse_sum * (1.0 / (n - 1));

    if (in_lcc[source]) {
      const int eccentricity = distance[queue[end - 1]];
      total += sum;
      if (total > max_count) return false;
      ++size;
      diameter = std::max(diameter, eccentricity);
      radius = std::min(radius, eccentricity);
    }

    // Traverse the implicit shortest-path DAG backwards. Stress counts
    // all prefix/suffix pairs, whereas betweenness splits credit by paths.
    for (int j = end - 1; j > 0; --j) {
      const int v = queue[j];
      betweenness[v] += dependency[v];
      stress[v] += paths[v] * suffixes[v];
      if (stress[v] > max_count) return false;
      const double coefficient = (1.0 + dependency[v]) / paths[v];
      for (int k = offset[v]; k < offset[v + 1]; ++k) {
        const int u = neighbours[k];
        if (distance[u] == distance[v] - 1 && u != source) {
          dependency[u] += paths[u] * coefficient;
          suffixes[u] += 1.0 + suffixes[v];
        }
      }
    }
    for (int j = 0; j < end; ++j) distance[queue[j]] = -1;
  }

  if (size < 2) return false;
  for (int i = 0; i < n; ++i) {
    betweenness[i] /= double(n - 1) * (n - 2);
    stress[i] *= 0.5;  // Undirected pairs were visited twice.
  }
  summary[0] = total / (double(size) * (size - 1));
  summary[1] = diameter;
  summary[2] = radius;
  return true;
}

// Allocate through R before entering C++ code with live vector objects.
// Never return partially accumulated results or unwind exceptions through R.
SEXP fused_paths(SEXP edges, SEXP in_lcc) {
  if (TYPEOF(edges) != INTSXP || TYPEOF(in_lcc) != LGLSXP ||
      XLENGTH(edges) < 2 || XLENGTH(edges) > 200000000 || XLENGTH(edges) % 2 ||
      XLENGTH(in_lcc) < 3 || XLENGTH(in_lcc) > 10000000) return R_NilValue;
  const int n = LENGTH(in_lcc), m = LENGTH(edges) / 2;
  SEXP result = PROTECT(Rf_allocVector(VECSXP, 5));
  for (int i = 0; i < 5; ++i) {
    SET_VECTOR_ELT(result, i, Rf_allocVector(REALSXP, i == 4 ? 3 : n));
  }
  bool ok = false;
  try {
    ok = calculate(n, m, INTEGER(edges), LOGICAL(in_lcc),
                   REAL(VECTOR_ELT(result, 0)), REAL(VECTOR_ELT(result, 1)),
                   REAL(VECTOR_ELT(result, 2)), REAL(VECTOR_ELT(result, 3)),
                   REAL(VECTOR_ELT(result, 4)));
  } catch (...) {
    ok = false;
  }
  UNPROTECT(1);
  return ok ? result : R_NilValue;
}

}  // namespace

extern "C" void attribute_visible R_init_cancerppir_paths(DllInfo* dll) {
  static const R_CallMethodDef methods[] = {
    {"fused_paths", reinterpret_cast<DL_FUNC>(&fused_paths), 2},
    {nullptr, nullptr, 0}
  };
  R_registerRoutines(dll, nullptr, methods, nullptr, nullptr);
  R_useDynamicSymbols(dll, FALSE);
  R_forceSymbols(dll, TRUE);
}
