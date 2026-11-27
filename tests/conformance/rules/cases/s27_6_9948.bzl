//! case: s27_6_9948
//! doc: spec
//! section: 27.6
//! title: both local method-reference spellings (Dup, this.Dup) called give copies outliving the
//!   receiver
//! rule: the instance is captured at formation — by reference for class- or interface-typed receivers,
//!   by copy for value-shaped receivers
//! cites: 27.6, 9.4, 28.9
//! expect: run
//! stdout: 2000
//! notes: Harvested from the #9492 review (r43-rev-c106-9492-ff3, corpus candidate
//!   both_local_method_reference_spellings). Outer forms Dup and Outer3 forms this.Dup, each as a local
//!   function value that is then called; both capture the record receiver by copy at formation. After
//!   the receiver's block ends, both results still read their 5-character name, 10 per iteration: 2000
//!   over 200 iterations.
module Conf;

public record N(Name: string, Age: int)
  public method Dup(): N => this;
  public method Outer(): N
    var f: () -> N := Dup;
    return f();
  end Outer;

  public method Outer3(): N
    var f: () -> N := this.Dup;
    return f();
  end Outer3;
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
        keep2 := n.Outer3();
      end;
      total := total + keep.Name.Length + keep2.Name.Length;
      i := i + 1;
    end while;
    Console.WriteLine(total);
  end Main;
end Program;
