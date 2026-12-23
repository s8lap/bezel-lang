//! case: s28_6_9977
//! doc: spec
//! section: 28.6
//! title: a lambda in the declaring class disposes another instance's owned field
//! rule: code of class C may dispose an owned field of any C instance it can reach
//! cites: 28.6
//! expect: run
//! output: dtor I\nend\ndtor I\ndtor I\ndtor I
//! issue: 11061
//! notes: Trace: the lambda body is code of C; b.F is disposed, then b.FN, a.F, a.FN at the scope ends. Base refuses.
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
  public method X(o: C)
    var f: () -> int := lambda() => do o.F.Dispose(); return 1; end;
    f();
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
