//! case: s22_5_9945
//! doc: spec
//! section: 22.5
//! title: named arguments written lambda first bind by name for a non-generic method
//! rule: Named arguments may appear in any order after positional arguments.
//! cites: 22.5
//! expect: run
//! output: 4
//! issue: 10061
//! notes: Harvested by R44 h09 from the c26d review probe; verdict traced from the cited sentence.
module Conf;
// trace: Plain(x: int, f: (int) -> int): `f := lambda(v) => v + 1, x := 3` bind by name; v is int from the parameter type; Plain returns f(3) = 4.

public class G
  public static method Plain(x: int, f: (int) -> int): int
    return f(x);
  end Plain;
end G;
public class Program
  public static method Main(): int
    Console.WriteLine(G.Plain(f := lambda(v) => v + 1, x := 3).ToString());
    return 0;
  end Main;
end Program;
