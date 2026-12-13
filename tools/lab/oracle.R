# Independent reference for the fixture used in tests/test_studies.cpp
wealth <- c(100, 110, 99, 120, 105)
base <- c(100, 108, 100, 110, 102)
returns <- function(x) diff(x) / head(x, -1) - .001
a <- returns(wealth)
b <- returns(base)
fit <- lm(a ~ b)
values <- c(coef(fit), mean(a)/coef(fit)[2], sum(pmax(a,0))/sum(pmax(-a,0)),
            sqrt(mean(tail((1-wealth/cummax(wealth))^2,-1))), sd(a-b), mean(a-b)/sd(a-b))
expected <- c(.008572711905853939,1.6723498911260972,.012425810615690213,
              1.3661727406220798,.0800390529679106,.07222383555998246,.18665084215091224)
stopifnot(max(abs(unname(values)-expected)) < 1e-12)
cat("R reference: all seven per-period statistics matched\n")
