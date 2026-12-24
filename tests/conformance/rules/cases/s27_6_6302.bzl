//! case: s27_6_6302
//! doc: spec
//! section: 27.6
//! title: a method reference over a generic method reads the instantiation's constraints
//! rule: … are read at the formation exactly as at a call with that list, and never at an invocation through the formed value, which reads the function type alone.
//! cites: 27.6, 14.1, 14.2
//! expect: run
//! stdout: rcddd
//! notes: r49-10019-rebase corpus-candidates/r02_record_methodref.bzl.
//!   The references `Math.Min<R>`, `Math.Max<NR<string>>` and
//!   `Math.Clamp<NR<string>>` are instantiation sites: the constraints are
//!   read at the formation, exactly as at a call with that list, and never
//!   at an invocation through the formed value. The first line is
//!   "rcddd".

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
public class G
  public static method Lo<Q>(a: Q, b: Q): Q where Q: IComparable<Q> => Math.Min(a, b);
  public static method Hi<Q>(a: Q, b: Q): Q where Q: IComparable<Q> => Math.Max(a, b);
  public static method Cl<Q>(v: Q, a: Q, b: Q): Q where Q: IComparable<Q> => Math.Clamp(v, a, b);
  public static method Ap<Q>(f: (Q, Q) -> Q, a: Q, b: Q): Q where Q: IComparable<Q> => f(a, b);
end G;
public class Program
  public static method Main(): int
    var q := new R(5, "q"); var r := new R(1, "r"); var c := new NR<string>("c", 9); var d := new NR<string>("d", 2);
    var f := Math.Min<R>; var g := Math.Max<NR<string>>; var h := Math.Clamp<NR<string>>;
    Console.WriteLine(f(q, r).s + g(c, d).lead + h(c, d, d).lead + G.Ap(Math.Min<NR<string>>, c, d).lead + G.Lo(c, d).lead);
    return 0;
  end Main;
end Program;
