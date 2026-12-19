// RUN: %bezelc -c -o %t.o %s
//
// Helper dependency artifact for xmod_phase3_heterogeneous_literal_10832.bzl.
// It carries its own trivial RUN line per the tests/lit convention (see
// xmod_static_interface_2294_lib.bzl): lit collects every `.bzl` under this
// directory, so a companion without one is reported UNRESOLVED. The RUN line
// also earns its keep — it asserts that the EXPORTER compiles, without which
// every reject the importer file pins would be meaningless.
//
// Issue #10832 / §14.5 phase 3 (v0.363): the library declares a generic
// whose first formal mentions the method's own type parameter, so a
// collection literal at that position is a T-mentioning argument position.
module LibP3Lit10832;

public static class Q10832
  // `xs: Array<T>` mentions T; `y: T` binds T from the second argument.
  public static method K<T>(xs: Array<T>, y: T): int
    return 7;
  end K;
end Q10832;
