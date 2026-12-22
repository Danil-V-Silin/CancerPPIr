testthat::test_that("optional fused path metrics match the reference on synthetic graphs", {
  testthat::skip_if(!all(nzchar(Sys.which(c("make", "g++")))), "No C++ build tools")
  root <- Sys.getenv("CANCERPPIR_PROJECT_ROOT")
  source(file.path(root, "tests", "check_fused_paths.R"), local = TRUE)
  testthat::expect_true(check_fused_paths(root))
})
