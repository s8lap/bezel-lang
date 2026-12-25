//! case: s9_2_6401
//! doc: spec
//! section: 9.2
//! title: a skipped explicit field is not rendered by the generated ToString
//! rule: A body-only record receives auto-generated `=`, `<>`, `Equals(T)`,
//!   `GetHashCode`, and `ToString` over its auto-properties (and only its
//!   auto-properties) …
//! cites: 9.2, 8.5
//! expect: run
//! stdout: Interval(Lo: 1, Hi: 5)
//! notes: Harvested from the rvm-11380 review's probe b01, the record the
//!   owner's ruling at #11381 names: "The generated ToString prints the
//!   auto-properties and nothing else. Interval prints as Interval(Lo: 1,
//!   Hi: 5)". The explicit field _cachedLen is marked equality skip, so it is
//!   removed from §9.2's membership computation and does not disqualify the
//!   record, and it is not an auto-property either, so the generated ToString
//!   covers the auto-properties Lo and Hi alone.
module M;

public record Interval
  public readonly property Lo: int;
  public readonly property Hi: int;
  private equality skip _cachedLen: int;

  public constructor(lo: int, hi: int)
    Lo := lo;
    Hi := hi;
    _cachedLen := hi - lo;
  end constructor;
end Interval;

public class Program
  public static method Main(): int
    var r := new Interval(1, 5);
    Console.WriteLine($"{r}");
    return 0;
  end Main;
end Program;
