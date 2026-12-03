//! case: s22_5_5302
//! doc: spec
//! section: 22.5
//! title: the same reordered named call with an int element is admitted
//! rule: Named arguments may appear in any order after positional arguments. Each
//!   supplied argument binds exactly one parameter and each parameter is bound
//!   by at most one supplied argument
//! cites: 22.5, 15.4, 5.1
//! expect: run
//! output: 1
//! issue: 10048
//! notes: Admitting twin: the int element converts to the Array<int> formal. Green
//!   on the base and tip.
module M;
import System;
public class G
  public static method Take<T>(xs: Array<T>, first: T, b: bool): int
    return xs.Count;
  end Take;
end G;
public class Program
  public static method Main(): int
    Console.WriteLine(G.Take(b := true, first := 1, xs := [1]).ToString());
    return 0;
  end Main;
end Program;
