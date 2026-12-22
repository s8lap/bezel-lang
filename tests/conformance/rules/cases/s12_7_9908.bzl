//! case: s12_7_9908
//! doc: spec
//! section: 12.7
//! title: a boxed entry of one instantiation does not pass as for another
//! rule: `is T` tests whether a value is an instance of `T` and produces `bool`.
//! cites: 12.7, 8.6
//! expect: run
//! output: 4
//!   not mine
//! issue: 10030
//! notes: Harvested from the rv-10030 review (probe f6).
module Conf;
import System;
import System.Collections;
public class Bx<K, V>
  public constructor() end constructor;
  public method Last(d: Dictionary<K, V>): Object
    var r: Object := "none";
    for var e in d do r := e; end for;
    return r;
  end Last;
  public method KeyOf(o: Object, dflt: K): K
    var u := o as DictionaryEntry<K, V>;
    if u is not null then return u.Key; end if;
    return dflt;
  end KeyOf;
end Bx;
public class Program
  public static method Main(): int
    var d2 := new Dictionary<int, int>(); d2.Add(4, 1);
    var b2 := new Bx<int, int>(); var b := new Bx<string, int>();
    var o2 := b2.Last(d2);
    Console.WriteLine(b2.KeyOf(o2, -1));
    Console.WriteLine(b.KeyOf(o2, "not mine"));
    return 0;
  end Main;
end Program;
