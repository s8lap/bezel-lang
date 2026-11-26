//! case: s2_3_9911
//! doc: spec
//! section: 2.3
//! title: user classes named like the stdlib spans keep their writable Start,
//!   Source and Length properties
//! rule: every other always-available name may be shadowed by local
//!   declarations under the normal
//! cites: 2.3, 9.4
//! expect: run
//! output: 11
//!   xy
//! notes: Harvested from the #9393 review (r43-rev-m186-9393, probe
//!   a03_user_shadow_span_array). Accepting twin of s9_4_9923 and s9_4_9924: the
//!   read-only rule is the stdlib record's, not the name's. Trace: Start is 3 and
//!   incremented to 4; Length is 7; 4 + 7 = 11; the sources x and y concatenate
//!   to xy.
module Conf;

import System;

public class ArraySpan<T>
  public property Start: int := 0;
  public property Source: string := "";
  public property Length: int := 0;
end ArraySpan;

public class ReadOnlyStringSpan
  public property Start: int := 0;
  public property Source: string := "";
end ReadOnlyStringSpan;

public class Program
  public static method Main(): int
    var a := new ArraySpan<int>();
    a.Start := 3;
    a.Source := "x";
    a.Length := 7;
    a.Start++;
    var r := new ReadOnlyStringSpan();
    r.Start := 1;
    r.Source := "y";
    Console.WriteLine(a.Start + a.Length);
    Console.WriteLine(a.Source + r.Source);
    return 0;
  end Main;
end Program;
