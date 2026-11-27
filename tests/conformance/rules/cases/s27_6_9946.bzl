//! case: s27_6_9946
//! doc: spec
//! section: 27.6
//! title: a bare call to a sibling member that returns this, assigned out of a scope block, 200x
//! rule: the instance is captured at formation — by reference for class- or interface-typed receivers,
//!   by copy for value-shaped receivers
//! cites: 27.6, 9.4, 28.9
//! expect: run
//! stdout: 1000
//! notes: Harvested from the #9492 review (r43-rev-c106-9492-ff3, corpus candidate
//!   bare_call_to_a_receiver_member). Outer calls Dup() without a receiver, which returns this; for a
//!   record receiver this is a copy, and keep receives it after the block that held n has ended. The
//!   value read after the block is the one the program computed, p plus four digits, 5 characters, so
//!   the total over 200 iterations is 1000.
module Conf;

public record N(Name: string, Age: int)
  public method Dup(): N => this;
  public method Outer(): N => Dup();
end N;

public class Program
  public static method Main()
    var i := 0;
    var total := 0;
    while i < 200 do
      var keep := new N("z", 1);
      var keep2 := new N("y", 1);
      do
        var n := new N("p" + (i + 1000).ToString(), 30);
        keep := n.Outer();
      end;
      total := total + keep.Name.Length;
      i := i + 1;
    end while;
    Console.WriteLine(total);
  end Main;
end Program;
