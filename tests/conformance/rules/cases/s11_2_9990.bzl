//! case: s11_2_9990
//! doc: spec
//! section: 11.2
//! title: a private CompareTo of a generic base is not the ordering of a subclass
//! rule: A class implements an interface implicitly
//! cites: 11.2, 14.2, 13.1
//! expect: run
//! output: 1\n1\n3\nSorted 123\nSortedSet 123\nSortedDict 123\nOrderBy 123\nThenBy 123\nDesc 321\nSort 123
//! notes: Trace: only the public CompareTo(Item?) implements IComparable<Item>, so every ordering is ascending in N: 1 < 2 < 3.
module Conf;
import System;
import System.Collections.Generic;

public interface IHasK
  method K(): int;
end IHasK;
public class Pb<K1> where K1: IHasK
  public N: int;
  public constructor(n: int) this.N := n; end constructor;
  private method CompareTo(other: K1): int => other.K() - this.N;
  public method Use(o: K1): int => this.CompareTo(o);
end Pb;
public class Item: Pb<Item>, IHasK, IComparable<Item>
  public constructor(n: int) base(n); end constructor;
  public method K(): int => this.N;
  public method CompareTo(other: Item?): int
    if other is null then return 1; end;
    return this.N - other.N;
  end CompareTo;
end Item;
public class G
  public static method Lo<Q>(a: Q, b: Q): Q where Q: IComparable<Q> => Math.Min(a, b);
  public static method Hi<Q>(a: Q, b: Q): Q where Q: IComparable<Q> => Math.Max(a, b);
  public static method Cl<Q>(v: Q, a: Q, b: Q): Q where Q: IComparable<Q> => Math.Clamp(v, a, b);
end G;
public class Program
  public static method Main(): int
    using var x := new Item(3); using var y := new Item(1); using var z := new Item(2);
    Console.WriteLine(Math.Min(x, y).N.ToString());
    Console.WriteLine(G.Lo(x, y).N.ToString());
    Console.WriteLine(Math.Max(x, y).N.ToString());
    var arr := new Array<Item>(); arr.Add(x); arr.Add(y); arr.Add(z);
    using var sd := arr.Sorted();
    Console.WriteLine("Sorted " + sd[0].N.ToString() + sd[1].N.ToString() + sd[2].N.ToString());
    var ss := new SortedSet<Item>(); ss.Add(x); ss.Add(y); ss.Add(z);
    var o1 := "SortedSet ";
    for var e in ss do o1 := o1 + e.N.ToString(); end for;
    Console.WriteLine(o1);
    var dd := new SortedDictionary<Item, int>(); dd.Add(x, 1); dd.Add(y, 2); dd.Add(z, 3);
    var o2 := "SortedDict ";
    for var e in dd do o2 := o2 + e.Key.N.ToString(); end for;
    Console.WriteLine(o2);
    var o3 := "OrderBy ";
    for var e in arr.OrderBy(lambda(q) => q) do o3 := o3 + e.N.ToString(); end for;
    Console.WriteLine(o3);
    var o4 := "ThenBy ";
    for var e in arr.OrderBy(lambda(q) => 1).ThenBy(lambda(q) => q) do o4 := o4 + e.N.ToString(); end for;
    Console.WriteLine(o4);
    var o5 := "Desc ";
    for var e in arr.OrderByDescending(lambda(q) => q) do o5 := o5 + e.N.ToString(); end for;
    Console.WriteLine(o5);
    arr.Sort();
    Console.WriteLine("Sort " + arr[0].N.ToString() + arr[1].N.ToString() + arr[2].N.ToString());

    return 0;
  end Main;
end Program;
