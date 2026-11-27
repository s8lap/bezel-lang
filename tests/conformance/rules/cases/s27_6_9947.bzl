//! case: s27_6_9947
//! doc: spec
//! section: 27.6
//! title: a local method reference to a record member, called, returns a copy that outlives the
//!   receiver, 200x
//! rule: the instance is captured at formation — by reference for class- or interface-typed receivers,
//!   by copy for value-shaped receivers
//! cites: 27.6, 9.4, 28.9
//! expect: run
//! stdout: 1000
//! notes: Harvested from the #9492 review (r43-rev-c106-9492-ff3, corpus candidate
//!   local_method_reference_then_called). Outer forms the method reference Dup as a local function
//!   value and calls it; the receiver is captured at formation by copy because N is a record, so the
//!   result is a value that still reads p plus four digits after the receiver's block has ended: 1000
//!   over 200 iterations.
module Conf;

public record N(Name: string, Age: int)
  public method Dup(): N => this;
  public method Outer(): N
    var f: () -> N := Dup;
    return f();
  end Outer;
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
