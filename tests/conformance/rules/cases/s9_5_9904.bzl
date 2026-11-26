//! case: s9_5_9904
//! doc: spec
//! section: 9.5
//! title: a with copy of a Range read from a class field replaces End, IsEndInclusive and Step
//! rule: `with` produces a copy with the named fields replaced — the original record value is unchanged
//! cites: 16.3
//! expect: run
//! output: 1 6 2 False 3 1
//!   9
//! notes: Harvested from the #9473 review (r43-rev-m193-9473, probe c_field). Range<T> is a record (stdlib
//!   9.8: Start, End, Step, IsEndInclusive).
module Conf;

import System;

public class Box
  public readonly R: Range<int>;
  public constructor(r: Range<int>)
    R := r;
  end constructor;
end Box;

public class Program
  public static method Main(): int
    var b := new Box(1..3);
    var c := b.R with(End := 6, IsEndInclusive := false, Step := 2);
    Console.WriteLine($"{c.Start} {c.End} {c.Step} {c.IsEndInclusive} {b.R.End} {b.R.Step}");
    var tot := 0;
    for var x in c do tot := tot + x; end for;
    Console.WriteLine($"{tot}");
    return 0;
  end Main;
end Program;
