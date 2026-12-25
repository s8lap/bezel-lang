//! case: s11_2_6404
//! doc: spec
//! section: 11.2
//! title: an abstract class that leaves out an indexer member of an interface it lists is rejected
//! rule: A member that the class neither implements nor inherits in a matching form is declared `public abstract` (§12.5), and leaving it out is a compile error at the class
//! cites: 11.2, 12.5, 23.4
//! expect: reject
//! diagnostic: does not implement
//! notes: r49-m79-11330 src/p11330_13.bzl.  The interface declares one
//!   indexer and the abstract class declares none, so the obligation is
//!   left open where an indexer has no `abstract` form to open it with.

module Conf;
public interface IListy
  property [i: int]: int;
end IListy;
public abstract class Base: IListy
  public method Twice(): int => 2;
end Base;
public class Program
  public static method Main(): int
    Console.WriteLine("ok");
    return 0;
  end Main;
end Program;
