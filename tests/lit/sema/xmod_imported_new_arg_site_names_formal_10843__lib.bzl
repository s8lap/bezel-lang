// RUN: %bezelc -c -o %t.o %s
//
// Helper dependency artifact for the xmod_imported_new_arg_site_names_formal_10843__*.bzl
// rows (issue #10843 / spec §2.8.2 clause 2, §2.8.3 rule 4, §5.1, v0.363). It
// carries its own trivial RUN line per the tests/lit convention (lit collects
// every `.bzl` under this directory, so a companion without one is reported
// UNRESOLVED — see tests/lit/README.md). The RUN line also earns its keep: it
// asserts the EXPORTER compiles, without which every importer row's result
// would be vacuous.
//
// One constructed type:
//
//   Box — a class with ONE explicit constructor, `n: int`. A `string`
//         argument does not convert to it, so `new Box("a")` is REFUSED by
//         §5.1.
module L10843;

public class Box
  public constructor(n: int) _n := n; end constructor;
  private _n: int;
end Box;
