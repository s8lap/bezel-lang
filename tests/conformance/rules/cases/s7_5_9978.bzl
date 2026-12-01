//! case: s7_5_9978
//! doc: spec
//! section: 7.5
//! title: the call spellings of ToString, Equals and GetHashCode through ?. perform the access
//! rule: `x?.M` returns null if `x` is null; otherwise it performs the access. The result type is
//!   always nullable
//! cites: 7.5, 8.1, 8.5
//! expect: run
//! output: plain
//!   Rec(X: 3)
//!   5
//!   3
//!   nul
//!   True
//!   True
//! issue: 9990
//! notes: ToString, Equals and GetHashCode are declared on every type (8.1), so x?.M performs the
//!   access x.M would: a class override, a positional record's rendering (8.5), an int?, and a
//!   string. A null receiver skips the access. Admitting controls for the #9990 read-spelling fix.
module Conf;
// trace: pp?.ToString() runs the override: "plain"; r?.ToString() is the record rendering Rec(X: 3) (8.5)
// trace: i?.ToString() on int? 5 is "5"; str?.ToString()?.Length is 3 for "hey"; the null Plain? gives "nul"
// trace: pp?.Equals(pp) is true for the same object; h is the present hash, so h <> null is True

public class Plain
  public constructor() end constructor;
  public override method ToString(): string
    return "plain";
  end ToString;
end Plain;

public record Rec(X: int);

public class Program
  public static method Main()
    using var p := new Plain();
    var pp: Plain? := p;
    Console.WriteLine(pp?.ToString() ?? "x");
    var r: Rec? := new Rec(3);
    Console.WriteLine(r?.ToString() ?? "x");
    var i: int? := 5;
    Console.WriteLine(i?.ToString() ?? "x");
    var str: string? := "hey";
    Console.WriteLine(str?.ToString()?.Length ?? -1);
    var nul: Plain? := null;
    Console.WriteLine(nul?.ToString() ?? "nul");
    Console.WriteLine(pp?.Equals(pp) ?? false);
    var h: int? := pp?.GetHashCode();
    Console.WriteLine(h <> null);
  end Main;
end Program;
