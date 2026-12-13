//! case: s22_6_9703
//! doc: spec
//! section: 22.6
//! title: a narrowed int? argument selects a record's primary (X: int) over a declared (x: long)
//! rule: **The argument's static type** is its type at the call: a read of a binding [§7.4](#sec-member-access-on-nullable-values) has narrowed non-null is of its non-nullable type
//! cites: 22.6
//! issue: 10682
//! expect: run
//! stdout: 7
//! notes: Harvested from the narrowed-args review (r46-rev-narrowed-args, probe s22_6_9708_record_combined_form_primary).
module App; import System;
// trace: nn is declared `int?` and holds 7, so §7.4 narrows it non-null and §22.6 reads it as `int`; the candidates are the record's primary `(X: int)` and its declared `(x: long)`, and the exact match wins over the int -> long widening, so the primary runs, X := 7, and r.X reads 7. The declared constructor would have set X := 1001.
public record R(X: int)
  public constructor(x: long) this(X := 1000 + 1); end constructor;
end R;
public class Program
  public static method Main(): int
    var nn: int? := 7;
    var r := new R(nn);
    Console.WriteLine(r.X);
    return 0;
  end Main;
end Program;
