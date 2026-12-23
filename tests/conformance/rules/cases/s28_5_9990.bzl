//! case: s28_5_9990
//! doc: spec
//! section: 28.5
//! title: an owned argument passed to a generic base through the clause is disposed once per object
//! rule: An instantiation of a generic declaration is the constructed type or
//!   constructed member obtained by substituting type arguments for its type
//!   parameters
//! cites: 28.5, 22.10, 14.1
//! expect: run
//! output: 20 0 20
//! notes: Trace: twenty constructions, none throws; each Cell is destroyed at its owner scope end.
module Conf;
import System;
public class St
  public static dis: int := 0;
  public static method Boom(k: int): int
    if k = 1 then throw new Exception("boom"); end if;
    return k;
  end Boom;
end St;
public class Cell
  public t: int;
  public constructor(k: int) t := k; end constructor;
  destructor St.dis := St.dis + 1; end destructor;
end Cell;
public class B<T>
  public owned it: Cell; public z: T?;
  public constructor(owned v: Cell) it := v; z := null; end constructor;
end B;
public class D(k: int): B<int>(new Cell(k)) end D;
public class Program
  public static method Main(): int
    var b := 0; var n := 0;
    for var i in 0..<20 do
      try
        using var d := new D(i);
        n := n + 1;
      catch
        Exception => do b := b + 1; end
      end try;
    end for;
    Console.WriteLine($"{n} {b} {St.dis}");
    return 0;
  end Main;
end Program;
