//! case: s28_11_5304
//! doc: spec
//! section: 28.11
//! title: a DictionaryEntry key fetched through a lambda that reads arr.First() twice stays readable
//! rule: copy out (a runtime-managed reference the copy holds — a
//!   `DictionaryEntry<string, V>`'s `Key` — keeps §28.9's unbounded lifetime
//!   through every later mutation or disposal of the collection)
//! cites: 28.9
//! expect: run
//! output: 690
//! issue: 8643
//! notes: Same indexer-get / copy-out row, with the entry fetched through a captured
//!   array inside a lambda called twice. 690 = 200 + 490.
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
    var f := lambda(): DictionaryEntry<string, int> => do return arr.First(); end;
    var e := f();
    var g := f();
    return e;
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
