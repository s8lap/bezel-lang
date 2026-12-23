//! case: s28_6_9983
//! doc: spec
//! section: 28.6
//! title: an owning-collection field of another instance may be disposed by the declaring class
//! rule: code of class C may dispose an owned field of any C instance it can reach
//! cites: 28.6
//! expect: run
//! output: dtor I\nend\ndtor I\ndtor I\ndtor I
//! issue: 11061
//! notes: Trace: X disposes b.F (one I). At scope end b.F is a no-op, then b.FN, a.F and a.FN give one I each. Base refuses o.F.Dispose().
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
