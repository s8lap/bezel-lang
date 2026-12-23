//! case: s28_6_9980
//! doc: spec
//! section: 28.6
//! title: a generic class disposes the owned field of another instance, also of another instantiation
//! rule: code of class C may dispose an owned field of any C instance it can reach
//! cites: 28.6, 14
//! expect: run
//! output: dtor I\ndtor I\nend\ndtor I
//! issue: 11061
//! notes: Trace: X disposes b.F, Y disposes c.F (both inside Bx); c, b have nothing left, a.F gives the last line. Base refuses o.F.Dispose().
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
public class Bx<T>
  public owned F: I := new I();
  public method X(o: Bx<T>)
    o.F.Dispose();
  end X;
  public method Y(o: Bx<string>?)
    o?.F?.Dispose();
  end Y;
end Bx;
public class Program
  public static method Main(): int
    using var a := new Bx<int>();
    using var b := new Bx<int>();
    using var c := new Bx<string>();
    a.X(b);
    a.Y(c);
    Console.WriteLine("end");
    return 0;
  end Main;
end Program;
