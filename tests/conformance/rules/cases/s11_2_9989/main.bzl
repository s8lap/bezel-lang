//! case: s11_2_9989
//! doc: spec
//! section: 11.2
//! title: an internal CompareTo of an imported generic base is not the ordering of the importer's class
//! rule: A class implements an interface implicitly
//! cites: 11.2, 14.2, 13.1
//! expect: run
//! output: 1\nSorted 123\nSortedSet 123\nSortedDict 123\nOrderBy 123\nThenBy 123\nDesc 321\nSort 123
//! notes: Harvested by R49 harvest4 from r49-10019. Trace: lib's internal CompareTo is not visible to Conf, and only the public CompareTo(Item?) implements IComparable<Item>: ascending in N.
module Conf;
import System;
import System.Collections.Generic;
import Lib;
public class Item: Pb<Item>, IHasK, IComparable<Item>
  public constructor(n: int) base(n); end constructor;
  public method K(): int => this.N;
  public method CompareTo(other: Item?): int
    if other is null then return 1; end;
    return this.N - other.N;
  end CompareTo;
end Item;
public class Program
  public static method Main(): int
    using var x := new Item(3); using var y := new Item(1); using var z := new Item(2);
    Console.WriteLine(Math.Min(x, y).N.ToString());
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
