//! case: s12_1_6401
//! doc: spec
//! section: 12.1
//! title: override on a property that only implements an interface property is rejected
//! rule: An `override` that matches no visible virtual member is a compile error
//! cites: 12.1, 11.2
//! expect: reject
//! diagnostic: matches no virtual member
//! notes: r49-m79-11330 src/p10934_03.bzl.  `ISized` declares a readonly
//!   property and no base class declares a virtual member of that name, so
//!   the marker names no override target.  The admitting twin is the same
//!   property without the marker (s11_2_9693 holds that shape).

module Conf;
public interface ISized
  readonly property Size: int;
end ISized;
public class Two: ISized
  public override property Size: int => 2;
end Two;
public class Program
  public static method Main(): int
    Console.WriteLine("ok");
    return 0;
  end Main;
end Program;
