//! case: s28_6_9982
//! doc: spec
//! section: 28.6
//! title: dispose-then-assign of another instance's owned field is admitted in the declaring class
//! rule: code of class C may dispose an owned field of any C instance it can reach
//! cites: 28.6, 28.7
//! expect: run
//! output: dtor I\nend\ndtor I\ndtor I\ndtor I\ndtor I
//! issue: 11061
//! notes: Trace: X disposes b.F's I, stores a new array with one I; scope end disposes b.F, b.FN, a.F, a.FN, one I each. Base refuses.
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
  public owned F: OwningArray<I> := new OwningArray<I>();
  public owned FN: OwningArray<I>? := new OwningArray<I>();
  public constructor()
    this.F.Add(new I());
    this.FN!.Add(new I());
  end constructor;
  public method X(o: C)
    o.F.Dispose();
    o.F := new OwningArray<I>();
    o.F.Add(new I());
  end X;
end C;
public class Program
  public static method Main(): int
    using var a := new C();
    using var b := new C();
    a.X(b);
    Console.WriteLine("end");
    return 0;
  end Main;
end Program;
