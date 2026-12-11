//! case: s2_7_9735
//! doc: spec
//! section: 2.7
//! title: a three-segment module name qualifies its own declarations
//! rule: **Otherwise, match the longest dotted prefix of the chain against an imported module's full
//!   name** (or the current module's). The remainder then resolves against that module's public
//!   declarations
//! cites: 2.7
//! expect: run
//! output: 1
//! notes: Harvested from rev-m93-ff1 (admit_own_module_dotted_qualifier_three_segments; #10625 and #10626
//!   shapes excluded). The source printed the enum's rendering; the underlying value is printed
//!   instead.
module A.B.C;
// trace: `A` is no bare name; rule 2 matches the longest dotted prefix `A.B.C` against the current module's full name; the remainder `Color.Green` resolves against the module's declarations: the second constant, underlying value 1 (§10.1).
public enum Color Red, Green; end Color;
public class Program
  public static method Main(): int
    var c: A.B.C.Color := A.B.C.Color.Green;
    Console.WriteLine(int(c).ToString());
    return 0;
  end Main;
end Program;
