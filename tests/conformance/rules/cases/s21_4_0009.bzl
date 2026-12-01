//! case: s21_4_0009
//! doc: spec
//! section: 21.4
//! title: widening annotations over a Queue, a SortedSet, an array literal and Dictionary.Values
//! rule: An optional type annotation must match or be implicitly convertible from the
//!   source's element type
//! cites: 21.4, 5.1
//! expect: run
//! output: 3
//!   4
//!   8
//!   9
//!   True
//!   4
//!   5
//!   1
//! notes: Harvested from the #9934 review (rev-c05-9934, probe for_annot_widening_over_stack_queue_set_list_literal;
//!   Stack is left out, its iteration order not being asserted here). Each source's element is int, and 5.1
//!   converts int to long and to double. Trace. The queue yields 3, 4 first-in first-out. The sorted set
//!   yields 8, 9 in ascending order as long, and as double the element 8.0 = 8.0 prints True once (the
//!   doubles are compared, not rendered). The array literal yields 4, 5 as long, and d.Values yields 1.
module Conf;

public class Program
  public static method Main()
    var q := new Queue<int>();
    q.Enqueue(3);
    q.Enqueue(4);
    for var x: long in q do Console.WriteLine(x); end for;
    var ss := new SortedSet<int>();
    ss.Add(9);
    ss.Add(8);
    for var x: long in ss do Console.WriteLine(x); end for;
    for var x: double in ss do
      if x = 8.0 then Console.WriteLine(true); end if;
    end for;
    for var x: long in [4, 5] do Console.WriteLine(x); end for;
    var d := new Dictionary<string, int>();
    d["a"] := 1;
    for var x: long in d.Values do Console.WriteLine(x); end for;
  end Main;
end Program;
