//! case: s9_5_9942
//! doc: spec
//! section: 9.5
//! title: with on a Span cannot name the computed property IsEmpty
//! rule: The named fields must be auto-generated positional-field properties (regardless of their read-only status), auto-properties declared in the record body, or public fields.
//! cites: 9.5, stdlib 4.14
//! expect: reject
//! diagnostic: IsEmpty
//! notes: Harvested from the #9394 review (r43-rev-m165-9394, p13). Span<T> declares IsEmpty as an
//!   expression-bodied property (`IsEmpty: bool => Length = 0`, stdlib 4.14), which is neither a positional
//!   component nor an auto-property with storage, so 9.5's target list excludes it. Accepting twin:
//!   s9_5_9940 (Start and Length, the real components).
module Conf;

public class Program
  public static method Main()
    using var b := new OwningBuffer<int>(8);
    var s := b.AsSpan();
    var t := s with(IsEmpty := true);
  end Main;
end Program;
