//! case: s26_5_8452
//! doc: spec
//! section: 26.5
//! title: an IEnumerable<T> extension reaches a Range receiver in field, member, lambda and string positions
//! rule: When an extension block is declared on a generic type (e.g. `extension IEnumerable<T>`), the block-level type parameter is inferred from the receiver's type
//! cites: 16.3, 26.4
//! expect: run
//! output: 9
//!   6
//!   7
//!   4
//!   3
//!   v=3
//! issue: 8536
//! notes: Harvested from the rev-m38 review, rewritten to count rather than add so the block-level T needs no arithmetic bound (spec 26.4 reads each block member as a generic method). Range<T> implements IEnumerable<T> (spec 16.3). Each position evaluates the extension call on a range literal.
module Conf;
// trace: field _f = (1..4).Cnt() = 4. Get() = (1..5).Cnt() + _f = 5 + 4 = 9. P = (1..6).Cnt() = 6. St() = (1..7).Cnt() = 7. Lam(): fn(4) = (1..4).Cnt() = 4. The conditional yields (1..3).Cnt() = 3. The interpolation renders v=3.
extension IEnumerable<T>
  public method Cnt(): int
    var n := 0;
    for var x in this do n := n + 1; end for;
    return n;
  end Cnt;
end;
public class H
  private _f: int := (1..4).Cnt();
  public method Get(): int => (1..5).Cnt() + this._f;
  public property P: int => (1..6).Cnt();
  public static method St(): int => (1..7).Cnt();
  public static method Lam(): int
    var fn := lambda(n: int) => (1..n).Cnt();
    return fn(4);
  end Lam;
end H;
public class C
  public static method Main(): int
    var h := new H();
    Console.WriteLine(h.Get());
    Console.WriteLine(h.P);
    Console.WriteLine(H.St());
    Console.WriteLine(H.Lam());
    var x := (if true then (1..3).Cnt() else 0);
    Console.WriteLine(x);
    var s := $"v={(1..3).Cnt()}";
    Console.WriteLine(s);
    return 0;
  end Main;
end C;
