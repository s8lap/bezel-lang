//! case: s7_4_6301
//! doc: spec
//! section: 7.4
//! title: a narrowed operand is ordered by the witness its generic base declares
//! rule: Narrowing also applies after early return, after `is not null`, inside the controlled block of a successful `is` test
//! cites: 7.4, 14.2, 14.1
//! expect: run
//! stdout: yxyy yxxy null
//! notes: r49-10019-rebase corpus-candidates/c01_genbase_narrow_param.bzl.
//!   `a: Item?` is narrowed by the early return, so `Math.Min(a, b)` reads
//!   `Item`'s witness, the `CompareTo(other: Item)` its generic base `B`
//!   declares; the first line is "yxyy yxxy null".

module P;
public interface IHasK
  method K(): int;
end IHasK;
public class B<X0, K1>: IComparable<K1> where K1: IHasK
  public T0: X0;
  public V: int;
  public constructor(t: X0, v: int) this.T0 := t; this.V := v; end constructor;
  public method CompareTo(other: K1): int => this.V - other.K();
end B;
public class Item: B<string, Item>, IHasK
  public Tag: string;
  public constructor(a: int, t: string) base("p" + t, a); this.Tag := t; end constructor;
  public method K(): int => this.V;
end Item;
public class H
  public static method Go(a: Item?, b: Item): string
    if a is null then return "null"; end;
    return Math.Min(a, b).Tag + Math.Max(b, a).Tag + Math.Clamp(a, b, b).Tag + Math.Min<Item>(b, a).Tag;
  end Go;
end H;
public class Program
  public static method Main(): int
    using var x := new Item(3, "x"); using var y := new Item(1, "y"); using var z := new Item(2, "z");
    Console.WriteLine(H.Go(x, y) + " " + H.Go(y, x) + " " + H.Go(null, x));
    return 0;
  end Main;
end Program;
