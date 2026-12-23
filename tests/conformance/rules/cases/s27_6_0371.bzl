//! case: s27_6_0371
//! doc: spec
//! section: 27.6
//! title: a reference to a static method that lends is not formed at an iterable-returning slot
//! rule: a method or property reference whose result is a borrow, at any callee kind, is not formed against a
//!   target slot whose return is mint-announcing
//! cites: 27.6, 27.1.1, 28.3.6
//! expect: reject
//! diagnostic: IEnumerable
module Conf;

public class Program
  public static method Pass(q: Array<int>): Array<int> => q;
  public static method Main()
    var f: (Array<int>) -> IEnumerable<int> := Program.Pass;
    using var xs := new Array<int>();
    using var it := f(xs);
  end Main;
end Program;
