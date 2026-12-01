//! case: s14_1_9320
//! doc: spec
//! section: 14.1
//! title: a reader with an unrelated type parameter still reads the wrapped base at its instantiation
//! rule: An **instantiation** of a generic declaration is the constructed type or constructed member obtained by substituting type arguments for its type parameters
//! cites: 14.1, 12.1
//! expect: run
//! output: 1106
//!   1106
//!   1106
//!   1106
//!   1106
//! issue: 10010
//! notes: Harvested from the #10010 review (rev-m29, probe q8_cross; written fresh from 14.1). The
//!   readers Use3<T> and Use4<T, U> receive a W<string> or a W<U> and read b_i and b_t through W's
//!   members; the ambient T (int, double, string) is the reader's own and is not W's T, so every call
//!   reads the same layout, W<X> over Base<Pair<X>>.
module Conf;
// trace: for every W<X>: WI = 10, WS = 3, WM = 10 * 10 + 3 = 103. The readers return WI * 100 + WS + WM =
// trace: 1000 + 3 + 103 = 1106, for all five calls

public record Pair<T>(First: T, Second: int);

public class Base<T>
  protected b_t: T;
  protected b_i: int := 10;
  public constructor(t: T)
    b_t := t;
  end constructor;
end Base;

public class W<T>: Base<Pair<T>>
  public constructor(t: T)
    base(new Pair<T>(t, 3));
  end constructor;
  public property WI: int => b_i;
  public property WS: int => b_t.Second;
  public method WM(): int => b_i * 10 + b_t.Second;
end W;

public class Program
  public static method Use3<T>(w: W<string>, x: T): int => w.WI * 100 + w.WS + w.WM();
  public static method Use4<T, U>(w: W<U>, x: T): int => w.WI * 100 + w.WS + w.WM();

  public static method Main()
    using var w := new W<string>("z");
    Console.WriteLine(Use3<int>(w, 1).ToString());
    Console.WriteLine(Use3<double>(w, 1.5).ToString());
    using var w2 := new W<int>(5);
    Console.WriteLine(Use4<string, int>(w2, "a").ToString());
    Console.WriteLine(Use4<int, string>(w, 2).ToString());
    using var w3 := new W<double>(1.0);
    Console.WriteLine(Use4<int, double>(w3, 2).ToString());
  end Main;
end Program;
