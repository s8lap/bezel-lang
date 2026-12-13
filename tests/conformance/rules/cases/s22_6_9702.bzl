//! case: s22_6_9702
//! doc: spec
//! section: 22.6
//! title: a narrowed int? argument selects a record's primary (X: int) over (x: int?)
//! rule: **The argument's static type** is its type at the call: a read of a binding [§7.4](#sec-member-access-on-nullable-values) has narrowed non-null is of its non-nullable type
//! cites: 22.6
//! expect: run
//! output: 7
//!   -5
//! notes: Harvested from the narrowed-args review (r46-rev-narrowed-args, probe s22_6_9705_record_combined_form).
module App; import System;
// trace: nn is declared `int?` and holds 7, so §7.4 narrows it non-null and §22.6 reads it as `int`; the candidates are the record's primary `(X: int)` and its declared `(x: int?)`, and the exact match wins, so the primary runs and X := 7. p is declared `int?` and holds null, so it is NOT narrowed: its static type at the call is `int?`, which matches the declared `(x: int?)` exactly and does not reach `(X: int)` at all (no implicit conversion narrows a nullable to a non-nullable). So the declared constructor runs and X := (null ?? -5) = -5.
public record R(X: int)
  public constructor(x: int?) this(X := (x ?? -5)); end constructor;
end R;
public class Program
  public static method Main(): int
    var nn: int? := 7;
    var r := new R(nn);
    Console.WriteLine(r.X);
    var p: int? := null;
    var r2 := new R(p);
    Console.WriteLine(r2.X);
    return 0;
  end Main;
end Program;
