//! case: s22_5_9938
//! doc: spec
//! section: 22.5
//! title: named arguments in any order bind three generic type parameters by the parameter they name
//! rule: Named arguments may appear in any order after positional arguments.
//! cites: 22.5, 14.5
//! expect: run
//! output: 1|2.5|True
//!   1.5|s|3
//!   1.5|7|z
//! issue: 9328
//! notes: Harvested from the rev-m38 (#9328) review (probe p01; written fresh from 22.5 and 14.5
//!   (inference runs after named-argument binding fixes the argument-to-parameter correspondence))
module Conf;
// trace: Tri(c := true, a := 1, b := 2.5): a=1, b=2.5, c=true, so A=int, B=double, C=bool: "1|2.5|True".
// trace: Tri(b := "s", c := 3, a := 1.5): "1.5|s|3". Tri(1.5, c := "z", b := 7): a is positional: "1.5|7|z".

public class G
  public static method Tri<A, B, C>(a: A, b: B, c: C): string
    return a.ToString() + "|" + b.ToString() + "|" + c.ToString();
  end Tri;
end G;

public class Program
  public static method Main()
    Console.WriteLine(G.Tri(c := true, a := 1, b := 2.5));
    Console.WriteLine(G.Tri(b := "s", c := 3, a := 1.5));
    Console.WriteLine(G.Tri(1.5, c := "z", b := 7));
  end Main;
end Program;
