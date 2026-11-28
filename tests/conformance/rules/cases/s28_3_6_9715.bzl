//! case: s28_3_6_9715
//! doc: spec
//! section: 28.3.6
//! title: a static IOrderedEnumerable return carrying a parameter through a block body is rejected
//! rule: the derived interfaces themselves stay outside the head set at every declared-type-keyed
//!   boundary (the static-announcement rule above,
//! cites: 28.3.6, 28.3.5
//! expect: reject
//! diagnostic: borrow
//! notes: Harvested from the #9783 review (r43-rev-c231-9783, probe r09). IOrderedEnumerable<T> is a
//!   derived interface, outside the mint-announcing head set, so the static-return rule (28.3.6: a
//!   static method returning a class or interface type is a compile error unless the type announces
//!   the classification) rejects the declaration, and the returned parameter is a borrow in any case.
//!   Base: heap-use-after-free.
module Conf;

public class Program
  public static method P(o: IOrderedEnumerable<int>): IOrderedEnumerable<int>
    var t := o;
    return t;
  end P;

  public static method Main(): int
    var a: Array<int> := [3, 1, 2];
    var o := a.OrderBy(lambda(x) => x);
    Console.WriteLine(P(o).First());
    return 0;
  end Main;
end Program;
