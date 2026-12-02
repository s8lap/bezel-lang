//! case: s22_5_9944
//! doc: spec
//! section: 22.5
//! title: named arguments written in reverse order bind an annotated lambda to its parameter
//! rule: Named arguments may appear in any order after positional arguments.
//! cites: 22.5, 14.5
//! expect: run
//! output: hi!
//! issue: 10061
//! notes: Harvested by R44 h09 from the c26c review probe; verdict traced from the cited sentence.
module Conf;
// trace: MapIn<T, R>(x: T, f: (T) -> R): `f := lambda(v: string): string => v + "!"` and `x := "hi"` bind by name regardless of written order. The annotated lambda fixes T = string and R = string; MapIn returns f("hi") = "hi!".

public class G
  public static method MapIn<T, R>(x: T, f: (T) -> R): R
    return f(x);
  end MapIn;
end G;
public class Program
  public static method Main(): int
    var a := G.MapIn(f := lambda(v: string): string => v + "!", x := "hi");
    Console.WriteLine(a);
    return 0;
  end Main;
end Program;
