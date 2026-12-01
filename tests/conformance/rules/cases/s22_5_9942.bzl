//! case: s22_5_9942
//! doc: spec
//! section: 22.5
//! title: reordered named arguments take the T-typed result type from the named argument, not the position
//! rule: Named arguments may appear in any order after positional arguments.
//! cites: 22.5, 14.5
//! expect: run
//! output: 2.5hey
//! issue: 9328
//! notes: Harvested from the rev-m38 (#9328) review (probe p07; written fresh from 22.5 and 14.5 (T is
//!   inferred from the argument bound to x))
module Conf;
// trace: Id(x := 2.5, n := 1): x binds T = double, returns 2.5. Id1(n := 1, x := "hey"): T = string, returns "hey". Concatenated: "2.5hey".

public class G
  public static method Id<T>(n: int, x: T): T
    return x;
  end Id;
  public static method Id1<T>(x: T, n: int): T
    return x;
  end Id1;
end G;

public class Program
  public static method Main()
    var a: double := G.Id(x := 2.5, n := 1);
    var b: string := G.Id1(n := 1, x := "hey");
    Console.WriteLine(a.ToString() + b);
  end Main;
end Program;
