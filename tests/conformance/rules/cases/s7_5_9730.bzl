//! case: s7_5_9730
//! doc: spec
//! section: 7.5
//! title: this?.Equals and this?.GetHashCode on a positional record with a string field answer the `.` value
//! rule: `x?.M` returns null if `x` is null; otherwise it performs the access.
//! cites: 7.5, 8.3
//! expect: run
//! output: True
//!   False
//!   True
//! notes: Harvested from the #9523 review (r43-rev-c240-9523, probe p1.bzl, record part). `this` is
//!   never null, so `this?.M` is `this.M` lifted to a nullable result. The `?? false` and `??
//!   true` defaults are chosen so a null (wrongly skipped) answer prints the opposite of the
//!   expected line.
module Conf;

public record R(a: string, b: int)
  public method E1(o: R): bool? => this?.Equals(o);
  public method H1(): int? => this?.GetHashCode();
  public method H2(): int => this.GetHashCode();
end R;

public class Program
  public static method Main(): int
    var r := new R("q", 2);
    Console.WriteLine((r.E1(new R("q", 2)) ?? false).ToString());
    Console.WriteLine((r.E1(new R("q", 3)) ?? true).ToString());
    Console.WriteLine(((r.H1() ?? -1) = r.H2()).ToString());
    return 0;
  end Main;
end Program;
