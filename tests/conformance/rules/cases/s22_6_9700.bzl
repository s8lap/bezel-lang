//! case: s22_6_9700
//! doc: spec
//! section: 22.6
//! title: a narrowed int? argument selects a primary (X: int) ctor over a declared (x: int?)
//! rule: **The argument's static type** is its type at the call: a read of a binding [§7.4](#sec-member-access-on-nullable-values) has narrowed non-null is of its non-nullable type
//! cites: 22.6
//! expect: run
//! stdout: 7
//! notes: Harvested from the narrowed-args review (r46-rev-narrowed-args, probe s22_6_9706_class_combined_form_primary).
module App; import System;
// trace: n is declared `int?` and holds 7, so §7.4 narrows it non-null; §22.6 reads a narrowed-non-null binding as its non-nullable type, so the argument's static type at the call is `int`. The candidates are the class's primary constructor `(X: int)` and its declared `(x: int?)`. §22.6's ranking says the exact match is the only relation that distinguishes two applicable candidates: `int` matches `X: int` exactly and reaches `x: int?` only by the nullable-widening conversion, so the primary constructor runs, capturing X := 7, and P reads 7. The declared constructor would have run `this((x ?? 0) + 1000)` and P would have read 1007.
public class C(X: int)
  public readonly property P: int := X;
  public constructor(x: int?) this((x ?? 0) + 1000); end constructor;
end C;
public class Program
  public static method Main(): int
    var n: int? := 7;
    var c := new C(n);
    Console.WriteLine(c.P);
    return 0;
  end Main;
end Program;
