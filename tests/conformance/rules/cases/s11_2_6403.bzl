//! case: s11_2_6403
//! doc: spec
//! section: 11.2
//! title: an abstract class declares the static member of an interface it lists with a body
//! rule: A static interface member (§11.8) has no `abstract` form in a class, so the class declares it with a body or inherits one that matches.
//! cites: 11.2, 11.8
//! expect: run
//! stdout: b75000000000
//! notes: the coordinator's n11330/abs.bzl.  The abstract base `B` declares
//!   the interface's static member with a body — the clause's first arm —
//!   and `D` inherits it.

module Conf;
import System;
public interface IMake
  static method Tag(x: int): string;
  static method Num(): long;
end IMake;
public abstract class B: IMake
  public static method Tag(x: int): string => "b" + x.ToString();
  public static method Num(): long => 5000000000L;
end B;
public class D: B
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
