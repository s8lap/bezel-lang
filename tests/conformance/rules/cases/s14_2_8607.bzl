//! case: s14_2_8607
//! doc: spec
//! section: 14.2
//! title: a member read through an interface bound has the bound's type
//! rule: Non-nullable types conforming to `IFoo`: classes implementing it,
//!   records and enums implementing it, interfaces extending it, `IFoo`
//!   itself … Inside the generic body, T's surface includes IFoo's members,
//!   regardless of which conformance category T belongs to
//! cites: 14.2, 11.2
//! expect: run
//! output: abab
//! notes: r49-10907 corpus-candidates/iface.bzl — the #10878 shape at an
//!   interface bound: the members `Q()` and `R` read through the bound have the
//!   bound's type argument.
module P;
public interface IQ<Z>
  method Q(): Z;
  readonly property R: Z;
end IQ;
public class CQ(v: string): IQ<string>
  public method Q(): string => v;
  public property R: string => v;
end CQ;
public class G
  public static method L<T>(x: T): string where T: IQ<string> => x.Q() + x.R;
end G;
public class Program
  public static method Main(): int
    using var x := new CQ("ab");
    Console.WriteLine(G.L(x));
    return 0;
  end Main;
end Program;
