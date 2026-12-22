# Standalone synthetic check, also run by testthat when a compiler is available.
# From the project root: Rscript tests/check_fused_paths.R [--benchmark]
check_fused_paths <- function(root, benchmark = FALSE) {
  tmp <- tempfile("fused-paths-")
  dir.create(file.path(tmp, "src"), recursive = TRUE)
  old_root <- options(cancerppir.project_root = tmp)
  previous <- Sys.getenv("CANCERPPIR_PATH_BACKEND", unset = NA_character_)
  cwd <- getwd()
  on.exit({
    setwd(cwd)
    options(old_root)
    if (is.na(previous)) {
      Sys.unsetenv("CANCERPPIR_PATH_BACKEND")
    } else {
      Sys.setenv(CANCERPPIR_PATH_BACKEND = previous)
    }
    unlink(tmp, recursive = TRUE)
  })

  ring <- igraph::make_ring(4L)
  mask <- rep(TRUE, 4L)
  Sys.unsetenv("CANCERPPIR_PATH_BACKEND")
  output <- capture.output(
    default <- cancerppir_path_metrics(ring, ring, mask), type = "message"
  )
  stopifnot(!length(output), identical(default, cancerppir_reference_paths(ring, ring)))

  Sys.setenv(CANCERPPIR_PATH_BACKEND = "fused")
  fallback <- function(g, in_lcc = rep(TRUE, igraph::gorder(g))) {
    output <- capture.output(
      actual <- cancerppir_path_metrics(g, g, in_lcc), type = "message"
    )
    stopifnot(
      any(grepl("Using reference path metrics", output, fixed = TRUE)),
      identical(actual, cancerppir_reference_paths(g, g))
    )
  }
  fallback(ring)  # No library yet.

  # Build a clean copy; never load or overwrite a user's existing binary.
  stopifnot(file.copy(file.path(root, "src", "cancerppir_paths.cpp"), file.path(tmp, "src")))
  setwd(file.path(tmp, "src"))
  build <- system2(
    file.path(R.home("bin"), "R"), c("CMD", "SHLIB", "cancerppir_paths.cpp"),
    stdout = TRUE, stderr = TRUE
  )
  if (!is.null(attr(build, "status"))) stop(paste(build, collapse = "\n"))
  setwd(cwd)

  compare <- function(g, time = FALSE) {
    components <- igraph::components(g)
    in_lcc <- components$membership == which.max(components$csize)
    lcc <- igraph::induced_subgraph(g, which(in_lcc))
    reference <- function() cancerppir_reference_paths(g, lcc)
    fused <- function() cancerppir_fused_paths(g, in_lcc)
    expected <- reference()
    actual <- fused()  # Direct call: a silent fallback cannot pass this check.
    stopifnot(
      identical(names(actual), names(expected)),
      identical(actual, cancerppir_path_metrics(g, lcc, in_lcc))
    )
    for (metric in names(expected)) {
      a <- as.numeric(actual[[metric]])
      b <- as.numeric(expected[[metric]])
      stopifnot(identical(is.na(a), is.na(b)))
      if (metric %in% c("closeness", "harmonic_closeness", "average_path_lcc")) {
        stopifnot(all(abs(a[!is.na(a)] - b[!is.na(b)]) <= 1e-12))
      } else {
        stopifnot(identical(a, b))
      }
    }
    scores <- function(x) {
      n <- igraph::gorder(g)
      calculate_candidate_score(
        as.numeric(igraph::degree(g)), as.numeric(x$betweenness),
        as.numeric(x$stress_centrality), rep(1, n), rep(2, n)
      )
    }
    stopifnot(identical(scores(expected), scores(actual)))
    if (time) {
      elapsed <- function(f) median(replicate(5L, system.time(f())[["elapsed"]]))
      baseline <- elapsed(reference)
      native <- elapsed(fused)
      cat(sprintf(
        "%d vertices, %d edges: reference %.3f s, fused %.3f s (%.2fx)\n",
        igraph::gorder(g), igraph::gsize(g), baseline, native, baseline / native
      ))
    }
  }

  compare(ring)  # Equal-length paths.
  compare(igraph::make_full_graph(7L))
  compare(igraph::make_star(19L, mode = "undirected"))
  compare(igraph::make_lattice(c(9L, 9L)))  # Sensitive to rounding in tied ranks.
  compare(igraph::disjoint_union(
    igraph::make_ring(5L), igraph::make_full_graph(5L),
    igraph::make_empty_graph(3L, directed = FALSE)
  ))
  with_preserved_random_seed(1729L, {
    for (i in seq_len(10L)) compare(igraph::sample_gnm(40L, 60L + i))
    if (benchmark) compare(igraph::sample_gnm(800L, 3200L), time = TRUE)
  })

  fallback(igraph::set_edge_attr(ring, "weight", value = 1:4))
  fallback(igraph::make_ring(4L, directed = TRUE))
  fallback(igraph::add_edges(ring, c(1L, 2L)))
  fallback(igraph::add_edges(ring, c(1L, 1L)))
  fallback(igraph::make_full_graph(2L))
  fallback(igraph::make_lattice(c(30L, 30L)))  # More than 2^53 shortest paths.
  invisible(TRUE)
}

if (sys.nframe() == 0L) {
  source("R/load_all.R")
  load_cancerppir_modules()
  check_fused_paths(getwd(), "--benchmark" %in% commandArgs(TRUE))
  cat("Synthetic fused path checks passed.\n")
}
