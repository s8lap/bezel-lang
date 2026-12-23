//! case: s27_1_1_0371
//! doc: spec
//! section: 27.1.1
//! title: a function value that lends is not usable at an iterable-returning slot
//! rule: A lending value is not usable where the target's return slot is mint-announcing, although the types
//!   convert
//! cites: 27.1.1, 28.3.5
//! expect: reject
//! diagnostic: IEnumerable
module Conf;

public class Program
  public static method Main()
    using var xs := new Array<int>();
    var g: () -> Array<int> := lambda() => xs;
    var f: () -> IEnumerable<int> := g;
    using var it := f();
  end Main;
end Program;
