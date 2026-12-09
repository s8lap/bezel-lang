//! case: s26_5_8454
//! doc: spec
//! section: 26.5
//! title: an extension on IEnumerable<T> over a Range raises from its body, directly and through a nested call
//! rule: When an extension block is declared on a generic type (e.g. `extension IEnumerable<T>`), the block-level type parameter is inferred from the receiver's type
//! cites: 16.3, 26.4
//! expect: run
//! output: caught
//!   caught
//! issue: 8536
//! notes: Harvested from the rev-m38 review, rewritten to count rather than add so the block-level T needs no arithmetic bound (spec 26.4 reads each block member as a generic method). Range<T> implements IEnumerable<T> (spec 16.3). The raise leaves the loop mid-iteration and propagates out of the extension call to the caller's handler.
module Conf;
// trace: Thrower(k) raises InvalidOperationException at the k-th value. (1..8).Thrower(5) raises at the 5th value so the catch arm prints caught. NestedThrow() over (1..5) first calls (1..3).Thrower(2), which raises at the 2nd value, so the catch arm prints caught.
extension IEnumerable<T>
  public method Cnt(): int
    var n := 0;
    for var x in this do n := n + 1; end for;
    return n;
  end Cnt;
  public method Thrower(k: int): int
    var n := 0;
    for var x in this do
      n := n + 1;
      if n = k then throw new InvalidOperationException("boom"); end if;
    end for;
    return 0;
  end Thrower;
  public method NestedThrow(): int => (1..3).Thrower(2) + this.Cnt();
end;
public class C
  public static method Main(): int
    try
      Console.WriteLine((1..8).Thrower(5));
    catch
      InvalidOperationException => Console.WriteLine("caught")
    end try;
    try
      Console.WriteLine((1..5).NestedThrow());
    catch
      InvalidOperationException => Console.WriteLine("caught")
    end try;
    return 0;
  end Main;
end C;
