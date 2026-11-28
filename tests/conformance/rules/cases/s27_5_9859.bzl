//! case: s27_5_9859
//! doc: spec
//! section: 27.5
//! title: a closure at T = string? returns the same value to a bind and to a ?? read
//! rule: A lambda may reference variables from its enclosing scope.
//! cites: 27.5, 7.1
//! expect: run
//! stdout: 1380
//! notes: Harvested from the #9120 follow-up (r43-rev-c174-9120reg) review (probes
//!   mine/e_coalesce, e_ifnn, e_field, e_reassign, e_stringN, e_null_arg, e_owned). The
//!   generic M<T> returns a closure with the declared result type T?, instantiated at
//!   string so the result is string?; the bound closure result is read after the call
//!   (7.1, 27.5). 690 is the total of len("v" + j) over j = 0..199: 10 values of 2, 90 of
//!   3, 100 of 4. The string is read twice per pass, through the bound result and through
//!   a ?? whose left operand is non-null. Trace: 2 * 690 = 1380. Measured on the parent of
//!   the the #9120 regression fix: this row is red there (the base crashes at run time
//!   (exit -6)) and green on the tip.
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
      var s: string? := "v" + j.ToString();
      var f := Program.M<string?>(s);
      var r := f();
      if r <> null then t := t + r!.Length; end;
      t := t + (f() ?? "xx").Length;
    end;
    return t;
  end Run;
  public static method Main(): int
    Console.WriteLine(Program.Run());
    return 0;
  end Main;
end Program;
