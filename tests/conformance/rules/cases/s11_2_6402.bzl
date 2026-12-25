//! case: s11_2_6402
//! doc: spec
//! section: 11.2
//! title: a class inherits the interface's static member from a generic base at a generic argument
//! rule: A static interface member (§11.8) has no `abstract` form in a class, so the class declares it with a body or inherits one that matches.
//! cites: 11.2, 11.8, 14.1
//! expect: run
//! stdout: g75000000000
//! notes: the coordinator's n11330/gend.bzl.  `D<V>` derives from `B<V>`, so
//!   the inherited static member is read at the instantiation
//!   `D<string>`; the call is `G.Go<D<string>>(7)`.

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
public class D<V>: B<V>, IMake
end D;
public class G
  public static method Go<T>(i: int): string where T: IMake => T.Tag(i) + T.Num().ToString();
end G;
public class Program
  public static method Main(): int
    Console.WriteLine(G.Go<D<string>>(7));
    return 0;
  end Main;
end Program;
