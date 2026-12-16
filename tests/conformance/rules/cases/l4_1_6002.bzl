//! case: l4_1_6002
//! doc: stdlib
//! section: 4.1
//! title: LinkedList.Contains and Remove over int elements keep their verdicts
//! rule: returns `true` iff it removed an element, and `false`, leaving the collection unchanged, when nothing
//!   matched
//! cites: 4.6
//! expect: run
//! output: True
//!   False
//!   False
//!   2
//!   True
//!   1
//!   False
//!   True
//! notes: Harvested from the #10674 review (rev-m01, producer probe linkedlist_int_contains_remove_verdict). The
//!   admitting twin of l4_1_6001 at a value element type, the shape the fix's function-slot gate must leave
//!   alone.
module Conf;
// trace: l = [10, 20]. Contains(10) true; Contains(30) false; Remove(30) false (nothing matched); Count 2; Remove(10)
// true; Count 1; Contains(10) false; Contains(20) true.

public class Program
  public static method Main()
    using var l := new LinkedList<int>();
    l.Add(10);
    l.Add(20);
    Console.WriteLine(l.Contains(10));
    Console.WriteLine(l.Contains(30));
    Console.WriteLine(l.Remove(30));
    Console.WriteLine(l.Count);
    Console.WriteLine(l.Remove(10));
    Console.WriteLine(l.Count);
    Console.WriteLine(l.Contains(10));
    Console.WriteLine(l.Contains(20));
  end Main;
end Program;
