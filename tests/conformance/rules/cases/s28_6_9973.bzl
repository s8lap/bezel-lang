//! case: s28_6_9973
//! doc: spec
//! section: 28.6
//! title: ?.Dispose() on an owned owning-collection local assigned on one branch is admitted
//! rule: an owned local or owned parameter
//! cites: 28.6
//! expect: run
//! output: dtor I\nend
//! notes: Trace: x is an owned local; the branch is taken, x?.Dispose() runs the element destructor once, before end.
module Conf;
import System;
import System.Collections.Generic;
import System.Threading;

public class I
  destructor
    Console.WriteLine("dtor I");
  end destructor;
end I;

public class Program
  public static method Main(): int
var x: OwningArray<I>? := null;
var c := 3;
if c > 2 then
  x := new OwningArray<I>();
  x!.Add(new I());
end if;
x?.Dispose();
Console.WriteLine("end");
return 0;
  end Main;
end Program;
