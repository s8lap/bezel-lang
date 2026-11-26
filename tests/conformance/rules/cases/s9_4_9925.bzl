//! case: s9_4_9925
//! doc: spec
//! section: 9.4
//! title: a Span element write and reads of the Start and Length components are
//!   admitted
//! rule: Properties auto-generated from positional fields are read-only.
//! cites: 9.4, 9.1
//! expect: run
//! output: 7
//!   8
//!   4
//!   5
//! notes: Harvested from the #9393 review (r43-rev-m186-9393, probe
//!   a04_span_element_write_and_reads). Accepting twin of s9_4_9923 and
//!   s9_4_9924: only assignment to a positional component is rejected; the
//!   elements the span windows are writable and the components are readable.
//!   Trace: s[0] := 7 and s[1] := 8 write the buffer; Start is 0 and Length is 4,
//!   so st + ln = 4; sp[2] := 5 writes the array element, read back as 5.
module Conf;

import System;

public class Program
  public static method Main(): int
    using var b := new OwningBuffer<byte>(4);
    var s := b.AsSpan();
    s[0] := 7;
    s[1] := 8;
    var st := s.Start;
    var ln := s.Length;
    Console.WriteLine(s[0]);
    Console.WriteLine(s[1]);
    Console.WriteLine(st + ln);
    var arr := new Array<int>(3, 0);
    var sp := arr.AsSpan();
    sp[2] := 5;
    Console.WriteLine(arr[2]);
    return 0;
  end Main;
end Program;
