//! case: s2_7_9734
//! doc: spec
//! section: 2.7
//! title: the own module's name qualifies generic arguments of several primitives and a function type
//! rule: **Otherwise, match the longest dotted prefix of the chain against an imported module's full
//!   name** (or the current module's). The remainder then resolves against that module's public
//!   declarations
//! cites: 2.7, 14.1
//! expect: run
//! output: 20
//! notes: Harvested from rev-m93-ff1 (admit_own_module_qualifier_generics_lambda; #10625 and #10626 shapes
//!   excluded). The source looped 100 times; one pass with fixed values is kept.
module ModX;
// trace: f(p) = 7 + 1 = 8. b.Value is "s7", Length 2. int(l.Value) = 7. int(d.Value) = int(2.0) = 2. 8 + 2 + 7 + 2 = 19; `ModX.Color.Green <> ModX.Color.Red` is true (distinct constants), +1 = 20.
public record P(X: int, Y: int);
public class Box<T>
  public constructor(v: T)
    Value := v;
  end constructor;
  public Value: T;
end Box;
public enum Color Red, Green; end Color;
public class Program
  public static method Main(): int
    using var b := new ModX.Box<string>("s7");
    using var d := new ModX.Box<double>(2.0);
    using var l := new ModX.Box<long>(7L);
    var p: ModX.P := new ModX.P(7, 1);
    var f: (ModX.P) -> int := lambda(q) => q.X + 1;
    var tot := f(p) + b.Value.Length + int(l.Value) + int(d.Value);
    if ModX.Color.Green <> ModX.Color.Red then tot := tot + 1; end if;
    Console.WriteLine(tot.ToString());
    return 0;
  end Main;
end Program;
