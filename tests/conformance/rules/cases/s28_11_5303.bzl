//! case: s28_11_5303
//! doc: spec
//! section: 28.11
//! title: a DictionaryEntry key copied out of ToArray()[0] stays readable after the collection is gone
//! rule: copy out (a runtime-managed reference the copy holds — a
//!   `DictionaryEntry<string, V>`'s `Key` — keeps §28.9's unbounded lifetime
//!   through every later mutation or disposal of the collection)
//! cites: 28.9
//! expect: run
//! output: 690
//! issue: 8643
//! notes: Indexer-get row: the copy's `Key` keeps its lifetime after the Dictionary
//!   is disposed. Per iteration the key `a{n}` has 1+L characters (MakeDict has
//!   `a{n}` and `bb{n}`; the first array element is the entry the program
//!   reads), the run prints 690 = 200 + 490. Control for the #8643 fix (the fix
//!   itself was rejected; this shape is green on the base and on the tip).
module M;
import System;
record R(Name: string, N: int);
class P
  public static method MakeDict(n: int): owned Dictionary<string, int>
    var d := new Dictionary<string, int>();
    d.Add($"a{n}", 1); d.Add($"bb{n}", 2);
    return d;
  end MakeDict;
  public static method MakeDict1(n: int): owned Dictionary<string, int>
    var d := new Dictionary<string, int>();
    d.Add($"a{n}", 1);
    return d;
  end MakeDict1;
  public static method MakeEntry(n: int): DictionaryEntry<string, int>
    var arr := MakeDict(n).ToArray();
    return arr[0];
  end MakeEntry;
end P;
class C
  public static method Main(): int
    var i := 0; var t := 0;
    while i < 200 do
      t := t + P.MakeEntry(i).Key.Length;
      i := i + 1;
    end while;
    Console.WriteLine(t);
    return 0;
  end Main;
end C;
