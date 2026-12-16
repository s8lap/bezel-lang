//! case: l4_1_6001
//! doc: stdlib
//! section: 4.1
//! title: LinkedList.Remove over closures removes the stored closure and reports false for another
//! rule: returns `true` iff it removed an element, and `false`, leaving the collection unchanged, when nothing
//!   matched
//! cites: 27.7.1, 4.6
//! expect: run
//! output: False
//!   1
//!   True
//!   0
//! notes: Harvested from the #10674 review (rev-m01, producer probe linkedlist_fn_remove_verdict). Output only: no
//!   leak count is asserted.
module Conf;
// trace: l holds f. Remove(g): g is a different closure, no element matches, false, list unchanged: Count 1. Remove(f):
// the stored closure equals itself (27.7.1), the element is removed, true: Count 0.

type Fn := () -> int;

public class Program
  public static method Main()
    using var l := new LinkedList<Fn>();
    var f := lambda() => 1;
    var g := lambda() => 2;
    l.Add(f);
    Console.WriteLine(l.Remove(g));
    Console.WriteLine(l.Count);
    Console.WriteLine(l.Remove(f));
    Console.WriteLine(l.Count);
  end Main;
end Program;
