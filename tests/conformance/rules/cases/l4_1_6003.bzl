//! case: l4_1_6003
//! doc: stdlib
//! section: 4.1
//! title: LinkedList.Contains and Remove over string elements compare by content
//! rule: returns `true` iff it removed an element, and `false`, leaving the collection unchanged, when nothing
//!   matched
//! cites: 3.1, 4.6
//! expect: run
//! output: True
//!   False
//!   False
//!   2
//!   True
//!   1
//!   False
//!   True
//! notes: Harvested from the #10674 review (rev-m01, producer probe linkedlist_string_contains_remove_verdict). The
//!   admitting twin of l4_1_6001 at a runtime-managed element type; the lookup argument is a distinct string
//!   value with equal content.
module Conf;
// trace: l = ["abc", "def"]. A string has content equality (3.1), so Contains("abc") is true and Contains("xyz") false;
// Remove("xyz") false, Count 2; Remove("abc") true, Count 1; Contains("abc") false; Contains("def") true.

public class Program
  public static method Main()
    using var l := new LinkedList<string>();
    l.Add("abc");
    l.Add("def");
    Console.WriteLine(l.Contains("abc"));
    Console.WriteLine(l.Contains("xyz"));
    Console.WriteLine(l.Remove("xyz"));
    Console.WriteLine(l.Count);
    Console.WriteLine(l.Remove("abc"));
    Console.WriteLine(l.Count);
    Console.WriteLine(l.Contains("abc"));
    Console.WriteLine(l.Contains("def"));
  end Main;
end Program;
