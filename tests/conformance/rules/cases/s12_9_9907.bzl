//! case: s12_9_9907
//! doc: spec
//! section: 12.9
//! title: Concat refuses an Array<string?> argument on an Array<string> receiver (the nullable view's reverse)
//! rule: the nullable view's reverse never does
//! cites: 12.9, 5, 7.1
//! expect: reject
//! diagnostic: the argument to `Concat` has element type
//! notes: Mirror of s12_9_9906 (receiver and argument swapped). The receiver fixes T to string and the argument is
//!   an IEnumerable<string?>: 12.9 says the nullable view's reverse never converts, because it would hand a
//!   null to a position typed non-nullable.
module Conf;

public class Program
  public static method Main()
    var a := new Array<string>();
    var b := new Array<string?>();
    Console.WriteLine(a.Concat(b).Count());
  end Main;
end Program;
