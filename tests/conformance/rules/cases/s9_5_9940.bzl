//! case: s9_5_9940
//! doc: spec
//! section: 9.5
//! title: chained with-updates of a span copy the named components and leave the source span unchanged
//! rule: `with` produces a copy with the named fields replaced — the original record value is unchanged.
//! cites: 9.5, stdlib 4.14
//! expect: run
//! output: 3 1 33 8
//! notes: Harvested from the #9394 review (r43-rev-m165-9394, p06_nested). Span<T>(Buffer, Start, Length) is a
//!   positional record (stdlib 4.14), so Start and Length are replaceable components (9.5, "regardless of
//!   their read-only status"). Trace: s views slots 0..7 of an 8-slot buffer with slot 3 holding 33; the chain
//!   ends at Start 3, Length 1, so t[0] reads Buffer[3 + 0] = 33; `s` itself still has Length 8. The buffer is
//!   the owning local of the run; neither span owns it.
module Conf;

public class Program
  public static method Main()
    using var b := new OwningBuffer<int>(8);
    var s := b.AsSpan();
    s[3] := 33;
    var t := s with(Length := 6) with(Start := 2) with(Start := 3, Length := 1);
    Console.WriteLine($"{t.Start} {t.Length} {t[0]} {s.Length}");
  end Main;
end Program;
