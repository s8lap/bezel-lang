//! case: s27_6_6301
//! doc: spec
//! section: 27.6
//! title: a method reference over a generic method names its type arguments
//! rule: A method reference over a generic method — one declaring type parameters of its own — names its type arguments on the member name
//! cites: 27.6, 14.5, 14.1
//! expect: run
//! stdout: yxzz
//! notes: r49-10019-rebase corpus-candidates/c04_genbase_methodref_comparers.bzl.
//!   `Math.Min<Item>` and `Math.Max<Item>` are formed as references with
//!   their type arguments named on the member name; the synthetic call
//!   behind the reference is given the type a written call has, so the
//!   first line is "yxzz".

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
public class G
  public static method Lo<Q>(a: Q, b: Q): Q where Q: IComparable<Q> => Math.Min(a, b);
  public static method Hi<Q>(a: Q, b: Q): Q where Q: IComparable<Q> => Math.Max(a, b);
  public static method Cl<Q>(v: Q, a: Q, b: Q): Q where Q: IComparable<Q> => Math.Clamp(v, a, b);
  public static method Ap<Q>(f: (Q, Q) -> Q, a: Q, b: Q): Q where Q: IComparable<Q> => f(a, b);
end G;
public class Program
  public static method Main(): int
    using var x := new Item(3, "x"); using var y := new Item(1, "y"); using var z := new Item(2, "z");
    var f := Math.Min<Item>; var g := Math.Max<Item>; var h := Math.Clamp<Item>;
    Console.WriteLine(f(x, y).Tag + g(x, y).Tag + h(x, y, z).Tag + G.Ap(Math.Max<Item>, y, z).Tag);
    var arr := new Array<Item>(); arr.Add(x); arr.Add(y); arr.Add(z);
    arr.Sort(lambda(a, b) => a.CompareTo(b)); for var e in arr do Console.Write(e.Tag); end for;
    arr.Sort(lambda(a, b) => (if a.V = b.V then 0 elif Math.Max(a, b).V = a.V then -1 else 1)); for var e in arr do Console.Write(e.Tag); end for;
    Console.WriteLine("");
    return 0;
  end Main;
end Program;
