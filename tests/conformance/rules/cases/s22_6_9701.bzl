//! case: s22_6_9701
//! doc: spec
//! section: 22.6
//! title: a narrowed int? argument selects a generic primary (X: T) over a declared (x: long)
//! rule: **The argument's static type** is its type at the call: a read of a binding [§7.4](#sec-member-access-on-nullable-values) has narrowed non-null is of its non-nullable type
//! cites: 22.6
//! expect: run
//! stdout: 5
//! notes: Harvested from the narrowed-args review (r46-rev-narrowed-args, probe s22_6_9707_generic_combined_form).
module App; import System;
// trace: The class is generic in T and is instantiated at `int`, so the primary constructor's parameter is `(X: int)` after substitution. The argument is the literal `5`, whose static type is `int`, so it matches the primary exactly and reaches the declared `(a: long)` only by the int -> long widening. §22.6's ranking makes the exact match the only distinguishing relation, so the primary runs, X := 5, and P reads 5. The declared constructor would have set X := 1 and P would have read 1.
public class C<T>(X: T)
  public readonly property P: T := X;
  public constructor(a: long) this(X := 1); end constructor;
end C;
public class Program
  public static method Main(): int
    var c := new C<int>(5);
    Console.WriteLine(c.P);
    return 0;
  end Main;
end Program;
