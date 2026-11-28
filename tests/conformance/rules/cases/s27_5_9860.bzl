//! case: s27_5_9860
//! doc: spec
//! section: 27.5
//! title: a closure at T = string? with a null on odd passes yields the ?? default there
//! rule: A lambda may reference variables from its enclosing scope.
//! cites: 27.5, 7.1
//! expect: run
//! stdout: 445
//! notes: Harvested from the #9120 follow-up (r43-rev-c174-9120reg) review (probes
//!   mine/e_coalesce, e_ifnn, e_field, e_reassign, e_stringN, e_null_arg, e_owned). Even
//!   passes carry "v" + j and odd passes carry null, for which ?? yields "x" (7.11).
//!   Trace: the even j are 0..198, with lengths 2 for 5 values (0..8), 3 for 45 values
//!   (10..98), 4 for 50 values (100..198) = 345; the 100 odd passes add 1 each = 100.
//!   Total 445. Measured on the parent of the the #9120 regression fix: this row is red
//!   there (the base crashes at run time (exit -6)) and green on the tip.
module Conf;
import System;

public class Program
  public static method M<T>(p: T): () -> T?
    return lambda(): T? => p;
  end M;
  public static method MB<T>(p: T): () -> T?
    return lambda(): T? => do return p; end;
  end MB;
  public static method Run(): int
    var t := 0;
    for var j in 0..<200 do
      var s: string? := null;
      if j mod 2 = 0 then s := "v" + j.ToString(); end;
      var f := Program.M<string?>(s);
      t := t + (f() ?? "x").Length;
    end;
    return t;
  end Run;
  public static method Main(): int
    Console.WriteLine(Program.Run());
    return 0;
  end Main;
end Program;
