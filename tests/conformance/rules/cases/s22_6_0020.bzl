//! case: s22_6_0020
//! doc: spec
//! section: 22.6
//! title: a record primary constructor is a candidate at new and wins on an exact match
//! rule: Methods and constructors may be overloaded by parameter list. ... A
//!   candidate is **unambiguously better** than another when it is
//!   better-or-equal on every argument position and strictly better (an exact
//!   match where the other converts) on at least one. The call resolves to a
//!   candidate that is unambiguously better than every other applicable
//!   candidate. **The argument's static type** is its type at the call: a read
//!   of a binding [§7.4](#sec-member-access-on-nullable-values) has narrowed
//!   non-null is of its non-nullable type
//! cites: 22.6, 9.3, 11.1, 5.1, 7.4
//! expect: run
//! output: 5
//!   5
module Conf;
// trace: the record's candidates are its generated primary `(X: int)` and its
// declared `(x: int?)` — one set, ranked by §22.6 (§9.3 judges the body's
// constructor against the primary in §22.6's overload identity). The literal
// `5` is an `int` at the call, so the primary is EXACT at it and the declared
// constructor only converts (`int` → `int?` is §5.1's nullable widening): the
// primary is unambiguously better, so it runs and X is 5. `n` is declared
// `int?` and holds 5, so §7.4 narrows it non-null ("from a declaration whose
// initializer is such an `expr` — `var x: T? := expr;`") and §22.6 reads it
// at its non-nullable type: `int` — the same exact match, so the primary runs
// again and X is 5. The declared constructor would have set X to 100. The
// sibling case s22_6_9703 states the same rule over a declared `(x: long)`.
public record R(X: int)
  public constructor(x: int?)
    X := 100;
  end constructor;
end R;

public class Program
  public static method Main()
    var a := new R(5);
    Console.WriteLine(a.X);
    var n: int? := 5;
    var b := new R(n);
    Console.WriteLine(b.X);
  end Main;
end Program;
