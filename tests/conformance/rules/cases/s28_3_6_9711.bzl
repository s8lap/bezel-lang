//! case: s28_3_6_9711
//! doc: spec
//! section: 28.3.6
//! title: a bare field read returned through an unmarked IEnumerable return is rejected (the spec's
//!   Feed.All)
//! rule: Returning a **borrow** — a bare field or property read, a plain parameter, a captured binding —
//!   is a compile error
//! cites: 28.3.6, 28.3.5
//! expect: reject
//! diagnostic: borrow
//! notes: Harvested from the #9783 review (r43-rev-c231-9783, probe r01). The spec's own example: `public
//!   method All(): IEnumerable<string> => _lines;` is marked `error (clause 6)` beside the admitted
//!   property, concrete-collection, iterator and forwarded-call forms (admitting twin: s28_3_6_9716).
//!   Green on staging.
module Conf;

public class Feed
  private owned _lines: Array<string> := new Array<string>();

  public method All(): IEnumerable<string> => _lines;
end Feed;

public class Program
  public static method Main(): int
    using var f := new Feed();
    Console.WriteLine(f.All().Count());
    return 0;
  end Main;
end Program;
