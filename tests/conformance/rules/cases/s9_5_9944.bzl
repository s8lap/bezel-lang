//! case: s9_5_9944
//! doc: spec
//! section: 9.5
//! title: a user record named Span is an ordinary record whose own components with can name
//! rule: The named fields must be auto-generated positional-field properties (regardless of their read-only status), auto-properties declared in the record body, or public fields.
//! cites: 9.5, 2.3
//! expect: run
//! output: 2 3
//! notes: Harvested from the #9394 review (r43-rev-m165-9394, p23_user_span; admitting twin of the span
//!   intrinsic arm). 2.3 lets a local declaration shadow an always-available name, so the module's own
//!   `Span<T>(Start, Length)` is a plain positional record: `with(Length := 2)` replaces the read-only
//!   component and keeps Start. The expected line is the copy's Length then the source's, unchanged.
module Conf;

public record Span<T>(Start: int, Length: int);

public class Program
  public static method Main()
    var s := new Span<int>(0, 3);
    var t := s with(Length := 2);
    Console.WriteLine($"{t.Length} {s.Length}");
  end Main;
end Program;
