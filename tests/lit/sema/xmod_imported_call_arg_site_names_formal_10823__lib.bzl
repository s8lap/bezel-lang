// RUN: %bezelc -c -o %t.o %s
//
// Helper dependency artifact for the xmod_imported_call_arg_site_names_formal_10823__*.bzl
// rows (issue #10823 / spec §2.8.2 clause 2, §5.1, v0.363). It carries its own
// trivial RUN line per the tests/lit convention (lit collects every `.bzl` under
// this directory, so a companion without one is reported UNRESOLVED — see
// tests/lit/README.md). The RUN line also earns its keep: it asserts the
// EXPORTER compiles, without which every importer row's result would be
// vacuous.
//
// Two callees, so the importer rows can say that the report names the FORMAL
// for a generic callee and for a non-generic one:
//
//   H    — a GENERIC with a function-typed formal `f: (T) -> int` (the
//          issue's shape). `IdentStr : (string) -> string` does not convert
//          to `(string) -> int`, so a call with a `string` argument is
//          REFUSED by §5.1.
//   Take — the NON-GENERIC twin, `n: int`.
module L10823;

public static class Q10823
  public static method H<T>(x: T, f: (T) -> int): int
    return 2;
  end H;

  public static method Take(n: int): int
    return n;
  end Take;

  public static method IdentStr(s: string): string
    return s;
  end IdentStr;
end Q10823;
