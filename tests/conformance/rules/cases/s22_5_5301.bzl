//! case: s22_5_5301
//! doc: spec
//! section: 22.5
//! title: a reordered named collection-literal argument is typed against the formal it names
//! rule: Named arguments may appear in any order after positional arguments. Each
//!   supplied argument binds exactly one parameter and each parameter is bound
//!   by at most one supplied argument
//! cites: 22.5, 15.4, 5.1
//! expect: reject
//! diagnostic: not implicitly convertible
//! issue: 10048
//! notes: #10048 repro: `xs := [true]` binds Array<T> with T := int from `first :=
//!   1`; the bool element is not implicitly convertible (5.1). On the base the
//!   bool was built into an Array<int> (ASan overflow); rejected on the tip.
module M;
import System;
public class G
  public static method Take<T>(xs: Array<T>, first: T, b: bool): int
    return xs.Count;
  end Take;
end G;
public class Program
  public static method Main(): int
    Console.WriteLine(G.Take(b := true, first := 1, xs := [true]).ToString());
    return 0;
  end Main;
end Program;
