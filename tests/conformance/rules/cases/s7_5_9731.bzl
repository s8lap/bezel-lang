//! case: s7_5_9731
//! doc: spec
//! section: 7.5
//! title: this?.Equals and this?.GetHashCode on an enum answer the `.` spelling's value
//! rule: `x?.M` returns null if `x` is null; otherwise it performs the access.
//! cites: 7.5, 8.3
//! expect: run
//! output: False
//!   True
//!   True
//! notes: Harvested from the #9523 review (r43-rev-c240-9523, probe p1.bzl, enum part). An enum's
//!   default Equals is underlying-integer equality (8.3 table), so A equals A and A differs
//!   from B.
module Conf;

public enum En A, B;
  public method E1(o: En): bool? => this?.Equals(o);
  public method H1(): int? => this?.GetHashCode();
  public method H2(): int => this.GetHashCode();
end En;

public class Program
  public static method Main(): int
    Console.WriteLine((En.A.E1(En.B) ?? true).ToString());
    Console.WriteLine((En.A.E1(En.A) ?? false).ToString());
    Console.WriteLine(((En.B.H1() ?? -1) = En.B.H2()).ToString());
    return 0;
  end Main;
end Program;
