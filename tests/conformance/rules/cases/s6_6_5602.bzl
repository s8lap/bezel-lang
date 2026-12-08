//! case: s6_6_5602
//! doc: spec
//! section: 6.6
//! title: ??= on a nullable int iterator parameter assigns before the first yield
//! rule: is not a read-modify-write: `x ??= e` assigns `e` only when `x`'s current
//!   value is null
//! cites: 29.3
//! expect: run
//! output: 5
//! issue: 9543
//! notes: It(null, 5): f is null, so f ??= n assigns 5; the iterator yields f! = 5
//!   and then ends. total = 5.
module M;
import System;
public class Program
  public static method It(f: int?, n: int): IEnumerable<int>
    f ??= n;
    yield return f!;
  end It;
  public static method Main(): int
    var total := 0;
    for var x in It(null, 5) do total := total + x; end for;
    Console.WriteLine(total); return 0;
  end Main;
end Program;
