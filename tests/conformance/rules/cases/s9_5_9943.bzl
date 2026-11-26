//! case: s9_5_9943
//! doc: spec
//! section: 9.5
//! title: with on an ArraySpan cannot name Buffer, which is not a component of ArraySpan
//! rule: The named fields must be auto-generated positional-field properties (regardless of their read-only status), auto-properties declared in the record body, or public fields.
//! cites: 9.5, 4.15
//! expect: reject
//! diagnostic: Buffer
//! notes: Harvested from the #9394 review (r43-rev-m165-9394, p14). ArraySpan<T>(Source, Start, Length) has no
//!   component named Buffer (that is the component of Span and ReadOnlySpan). Accepting twin: s9_5_9946
//!   (Source, the real component).
module Conf;

public class Program
  public static method Main()
    var a := new Array<int>();
    a.Add(1);
    var s := a.AsSpan();
    var t := s with(Buffer := a);
  end Main;
end Program;
