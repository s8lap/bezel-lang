//! case: s22_13_8503
//! doc: spec
//! section: 22.13
//! title: a static constructor and a static field initializer each run once when instances come first
//! rule: a type's static fields are initialized lazily on first use
//! cites: 22.13, 22.7
//! expect: run
//! output: init
//!   ctor 4
//!   A 4
//! issue: 7647
//! notes: Harvested by r47-h5. Verdict from the quoted sentence, hand-traced; green on the r30-c1 tip.
module Conf;
public class Helper
  public static method Next(): int
    Console.WriteLine("init");
    return 4;
  end Next;
end Helper;

public class T
  public static readonly A: int := Helper.Next();
  public v: int := 0;
  static constructor()
    Console.WriteLine($"ctor {T.A}");
  end constructor;
end T;

public class Program
  public static method Main()
    for var i in 0..<200 do
      using var t := new T();
    end;
    Console.WriteLine($"A {T.A}");
  end Main;
end Program;
