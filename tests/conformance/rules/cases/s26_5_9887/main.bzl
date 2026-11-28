//! case: s26_5_9887
//! doc: spec
//! section: 26.5
//! title: an executable class inheriting a virtual GetEnumerator from a library base reaches the
//!   extensions
//! rule: inherited (a base class declares them)
//! cites: 26.5, 14.2
//! expect: run
//! output: 600
//! notes: Harvested from the #9565 review (r43-rev-c239ff-9565, probe x5 (two-module)). C inherits LBase's
//!   GetEnumerator (En(4)); no LDer instance exists in the program, so Count is 4 per pass over 150
//!   passes is 600, never 9.
module M5;
import System;
import System.Collections;
import L5;

public interface IMine: IEnumerable<int>
end IMine;

public class C: LBase, IMine
  public constructor() base(); end constructor;
end C;

public class Program
  public static method Main(): int
    var i := 0;
    var t := 0;
    while i < 150 do
      using var c: IMine := new C();
      t := t + c.Count();
      i := i + 1;
    end;
    Console.WriteLine(t.ToString());
    return 0;
  end Main;
end Program;
