//! case: s28_11_5305
//! doc: spec
//! section: 28.11
//! title: an element copied out of an Array by First() and returned keeps its embedded string alive
//! rule: copy out (a runtime-managed reference the copy holds — a
//!   `DictionaryEntry<string, V>`'s `Key` — keeps §28.9's unbounded lifetime
//!   through every later mutation or disposal of the collection)
//! cites: 28.9
//! expect: run
//! output: 690
//! issue: 8643
//! notes: Copy-out row: the returned record copy keeps `Name` alive. Each Name is
//!   `a{n}` (1+L characters): 200 + 490 = 690. Green on the base and on the tip
//!   (control).
module M;
import System;
record R(N: long, Name: string);
class P
  public static method MakeEntry(n: int): R
    var s := new Array<R>();
    s.Add(new R(1, $"a{n}"));
    return s.First();
  end MakeEntry;
end P;
class C
  public static method Main(): int
    var i := 0; var t := 0;
    while i < 200 do
      t := t + P.MakeEntry(i).Name.Length;
      i := i + 1;
    end while;
    Console.WriteLine(t);
    return 0;
  end Main;
end C;
