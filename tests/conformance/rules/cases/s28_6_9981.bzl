//! case: s28_6_9981
//! doc: spec
//! section: 28.6
//! title: an owned field of a C read out of a Dictionary entry may be disposed by C
//! rule: code of class C may dispose an owned field of any C instance it can reach
//! cites: 28.6
//! expect: run
//! output: dtor I\nend\ndtor I
//! issue: 11061
//! notes: Trace: e.Value is a itself; its F is disposed in the loop, FN at the scope end of a, OF is empty. Base refuses.
module Conf;
import System;
import System.Collections.Generic;
import System.Threading;

public class I
  public N: int := 7;
  destructor
    Console.WriteLine("dtor I");
  end destructor;
end I;
public class C
  public owned F: I := new I();
  public owned FN: I? := new I();
  public owned OF: OwningArray<I> := new OwningArray<I>();
  public static method X(cs: Dictionary<int, C>)
    for var e in cs do
      e.Value.F.Dispose();
    end for;
  end X;
end C;
public class Program
  public static method Main(): int
    using var a := new C();
    using var cs := new Dictionary<int, C>();
    cs.Add(1, a);
    C.X(cs);
    Console.WriteLine("end");
    return 0;
  end Main;
end Program;
