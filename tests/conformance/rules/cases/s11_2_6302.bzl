//! case: s11_2_6302
//! doc: spec
//! section: 11.2
//! title: an implementation may widen a parameter to nullable and still order
//! rule: An implementation may declare a parameter as `T?` where the interface requires `T` (the implementation accepts more inputs than the interface promises to pass).
//! cites: 11.2, 14.2
//! expect: run
//! stdout: rqrdc
//! notes: r49-10019-rebase corpus-candidates/r01_record_narrowed.bzl.
//!   `NR<T>`'s `CompareTo(other: NR<T>?)` widens the interface's `T` to
//!   `T?`, which the rule admits; the record's own comparison orders the
//!   operands, so the first line is "rqrdc".

module P;
public record R(k: int, s: string): IComparable<R>
  public method CompareTo(other: R): int => this.k - other.k;
end R;
public record NR<T>(lead: T, v: int): IComparable<NR<T>>
  public method CompareTo(other: NR<T>?): int
    if other is null then return 1; end;
    return this.v - other.v;
  end CompareTo;
end NR;
public class H
  public static method Go(a: R?, b: R, c: NR<string>?, d: NR<string>): string
    if a is null or c is null then return "null"; end;
    return Math.Min(a, b).s + Math.Max(b, a).s + Math.Clamp(a, b, b).s + Math.Min(c, d).lead + Math.Max<NR<string>>(d, c).lead;
  end Go;
end H;
public class Program
  public static method Main(): int
    var q := new R(5, "q"); var r := new R(1, "r"); var c := new NR<string>("c", 9); var d := new NR<string>("d", 2);
    Console.WriteLine(H.Go(q, r, c, d));
    return 0;
  end Main;
end Program;
