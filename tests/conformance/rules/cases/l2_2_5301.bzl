//! case: l2_2_5301
//! doc: stdlib
//! section: 2.2
//! title: Math.Min and Math.Max over an interface type return the first argument on a tie across kinds
//! rule: `Min(a, b)` returns `a` when `a.CompareTo(b) <= 0` and `b` otherwise
//! cites: 2.8
//! expect: run
//! output: 400
//! issue: 10186
//! notes: E.Hi.CompareTo(n1) = 1 - 1 = 0, so Min(E.Hi, n1) returns a = E.Hi (Key 1);
//!   Max(n1, E.Hi) returns a = n1 (Key 1). 2 per iteration: 400. The stdlib
//!   sentence continues `so a tie returns a in both`.
module P;
public interface IFoo: IComparable<IFoo>
  method Key(): int;
end IFoo;
class Node: IFoo
  public V: int;
  public constructor(v: int) this.V := v; end constructor;
  public method Key(): int => this.V;
  public method CompareTo(other: IFoo): int => this.V - other.Key();
end Node;
enum E: IFoo
  Lo, Hi;
  public method Key(): int => int(this);
  public method CompareTo(other: IFoo): int => int(this) - other.Key();
end E;
enum F: IFoo
  A, B, C;
  public method Key(): int => int(this) + 10;
  public method CompareTo(other: IFoo): int => (int(this) + 10) - other.Key();
end F;
record R: IFoo
  public V: int;
  public constructor(v: int) this.V := v; end constructor;
  public method Key(): int => this.V;
  public method CompareTo(other: IFoo): int => this.V - other.Key();
end R;
public class Program
  public static method Sink(x: IFoo): int => x.Key();
  public static method Main(): int
    var s := 0;
    for var i in 0..<200 do
      using var n1 := new Node(1);
      s := s + Math.Min<IFoo>(E.Hi, n1).Key() + Math.Max<IFoo>(n1, E.Hi).Key();
    end for;
    Console.WriteLine(s.ToString());
    return 0;
  end Main;
end Program;
