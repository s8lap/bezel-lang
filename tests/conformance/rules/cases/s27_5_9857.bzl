//! case: s27_5_9857
//! doc: spec
//! section: 27.5
//! title: a string? closure result stored in a string? field is read back as the same string
//! rule: A lambda may reference variables from its enclosing scope.
//! cites: 27.5, 7.1, 7.4
//! expect: run
//! stdout: 690
//! notes: Harvested from the #9120 follow-up (r43-rev-c174-9120reg) review (probes
//!   mine/e_coalesce, e_ifnn, e_field, e_reassign, e_stringN, e_null_arg, e_owned). The
//!   generic M<T> returns a closure with the declared result type T?, instantiated at
//!   string so the result is string?; the bound closure result is read after the call
//!   (7.1, 27.5). 690 is the total of len("v" + j) over j = 0..199: 10 values of 2, 90 of
//!   3, 100 of 4. Each pass stores the result in h.S and reads its length back. Trace:
//!   690. Measured on the parent of the the #9120 regression fix: this row is red there
//!   (the base crashes at run time (exit -6)) and green on the tip.
module Conf;
import System;
public class Holder
  public S: string?;
  public constructor()
    this.S := null;
  end constructor;
end Holder;

public class Program
  public static method M<T>(p: T): () -> T?
    return lambda(): T? => p;
  end M;
  public static method MB<T>(p: T): () -> T?
    return lambda(): T? => do return p; end;
  end MB;
  public static method Run(): int
    var t := 0;
    var h := new Holder();
    for var j in 0..<200 do
      var s := "v" + j.ToString();
      var f := Program.M<string>(s);
      h.S := f();
      if h.S <> null then t := t + h.S!.Length; end;
    end;
    return t;
  end Run;
  public static method Main(): int
    Console.WriteLine(Program.Run());
    return 0;
  end Main;
end Program;
