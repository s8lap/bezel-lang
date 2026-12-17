//! case: s22_13_8504
//! doc: spec
//! section: 22.13
//! title: static fields initialize in textual order, then the static constructor runs once after them
//! rule: The static constructor, if any, runs after all static field initializers complete.
//! cites: 22.13
//! expect: run
//! output: init A
//!   init B
//!   ctor 4 5
//!   sum 1800
//! issue: 7647
//! notes: Harvested by r47-h5. Verdict from the quoted sentence, hand-traced; green on the r30-c1 tip.
module Conf;
public class Helper
  public static method Next(tag: string, v: int): int
    Console.WriteLine($"init {tag}");
    return v;
  end Next;
end Helper;

public class T
  public static readonly A: int := Helper.Next("A", 4);
  public static readonly B: int := Helper.Next("B", 5);
  static constructor()
    Console.WriteLine($"ctor {T.A} {T.B}");
  end constructor;
  public static method Get(): int => T.A + T.B;
end T;

public class Program
  public static method Main()
    var s := 0;
    for var i in 0..<200 do
      s := s + T.Get();
    end;
    Console.WriteLine($"sum {s}");
  end Main;
end Program;
