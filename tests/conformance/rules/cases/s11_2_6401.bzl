//! case: s11_2_6401
//! doc: spec
//! section: 11.2
//! title: a class inherits the static member of an interface it lists from a generic base
//! rule: A static interface member (§11.8) has no `abstract` form in a class, so the class declares it with a body or inherits one that matches.
//! cites: 11.2, 11.8, 14.1
//! expect: run
//! stdout: g75000000000
//! notes: the coordinator's n11330/gen.bzl.  `D` lists `IMake` and inherits
//!   the two static members from the generic base `B<string>`; the witness is
//!   read through the type parameter `T` of `G.Go`, so the call is
//!   `T.Tag(7)` and `T.Num()`.

module Conf;
import System;
public interface IMake
  static method Tag(x: int): string;
  static method Num(): long;
end IMake;
public class B<U>
  public static method Tag(x: int): string => "g" + x.ToString();
  public static method Num(): long => 5000000000L;
end B;
public class D: B<string>, IMake
end D;
public class G
  public static method Go<T>(i: int): string where T: IMake => T.Tag(i) + T.Num().ToString();
end G;
public class Program
  public static method Main(): int
    Console.WriteLine(G.Go<D>(7));
    return 0;
  end Main;
end Program;
