//! case: s26_5_8453
//! doc: spec
//! section: 26.5
//! title: an extension on IEnumerable<T> over a Range exits early and nests a second extension call
//! rule: When an extension block is declared on a generic type (e.g. `extension IEnumerable<T>`), the block-level type parameter is inferred from the receiver's type
//! cites: 16.3, 26.4
//! expect: run
//! output: 40
//!   9
//!   3
//!   30
//! issue: 8536
//! notes: Harvested from the rev-m38 review, rewritten to count rather than add so the block-level T needs no arithmetic bound (spec 26.4 reads each block member as a generic method). Range<T> implements IEnumerable<T> (spec 16.3). Early return leaves the loop mid-iteration, and one extension body calls another on a second range.
module Conf;
// trace: Early(k) returns n*10 when the k-th value is reached, so (1..8).Early(4) = 40. Nested() over (1..5) = 5 + (1..4).Cnt() = 5 + 4 = 9. Ret(3): n <= 5, (1..3).Cnt() = 3. Ret(9): n > 5, (1..9).Early(3) = 30.
extension IEnumerable<T>
  public method Cnt(): int
    var n := 0;
    for var x in this do n := n + 1; end for;
    return n;
  end Cnt;
  public method Early(k: int): int
    var n := 0;
    for var x in this do
      n := n + 1;
      if n = k then return n * 10; end if;
    end for;
    return -1;
  end Early;
  public method Nested(): int => this.Cnt() + (1..4).Cnt();
end;
public class D
  public static method Ret(n: int): int
    if n > 5 then return (1..n).Early(3); end if;
    return (1..n).Cnt();
  end Ret;
end D;
public class C
  public static method Main(): int
    Console.WriteLine((1..8).Early(4));
    Console.WriteLine((1..5).Nested());
    Console.WriteLine(D.Ret(3));
    Console.WriteLine(D.Ret(9));
    return 0;
  end Main;
end C;
