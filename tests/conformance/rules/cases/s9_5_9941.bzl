//! case: s9_5_9941
//! doc: spec
//! section: 9.5
//! title: with on a Span cannot name Source, which is not a component of Span
//! rule: The named fields must be auto-generated positional-field properties (regardless of their read-only status), auto-properties declared in the record body, or public fields.
//! cites: 9.5, stdlib 4.14
//! expect: reject
//! diagnostic: Source
//! notes: Harvested from the #9394 review (r43-rev-m165-9394, p13). Span<T>(Buffer, Start, Length) has no
//!   component named Source (that is the component of ArraySpan and ReadOnlyStringSpan), so the name is no
//!   positional-field property, no body auto-property and no public field of Span. Accepting twin:
//!   s9_5_9945 (Buffer, the real component).
module Conf;

public class Program
  public static method Main()
    using var b := new OwningBuffer<int>(8);
    var s := b.AsSpan();
    var t := s with(Source := b);
  end Main;
end Program;
