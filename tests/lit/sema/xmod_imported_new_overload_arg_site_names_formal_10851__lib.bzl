// RUN: %bezelc -c -o %t.o %s
//
// Helper dependency artifact for the
// xmod_imported_new_overload_arg_site_names_formal_10851__*.bzl rows (issue
// #10851 / spec §2.8.2 clause 2, §2.8.3 rule 4, §5.1, §22.6, v0.363). It
// carries its own trivial RUN line per the tests/lit convention (lit collects
// every `.bzl` under this directory, so a companion without one is reported
// UNRESOLVED — see tests/lit/README.md). The RUN line also earns its keep: it
// asserts the EXPORTER compiles, without which every importer row's result
// would be vacuous.
//
// One OVERLOADED constructed type:
//
//   Two — a class with TWO explicit constructors, `n: int` and
//         `a: int, b: int`. `new Two("a")` binds only the FIRST candidate by
//         §22.5 (the second leaves `b` unbound), so exactly ONE candidate
//         survives and the §5.1 per-argument check judges the argument
//         against that candidate's formal — a `string` argument does not
//         convert to `int`, so the call is REFUSED by §5.1.
module L10851;

public class Two
  public constructor(n: int) _n := n; end constructor;
  public constructor(a: int, b: int) _n := a + b; end constructor;
  private _n: int;
end Two;
