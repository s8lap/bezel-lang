//! case: s27_6_9976
//! doc: spec
//! section: 27.6
//! title: a reference to a member of a generic extension block bound by its qualifier returns the element
//! rule: A reference over a member of a **generic extension block** binds the block's parameters by its
//!   qualifier
//! cites: 27.6, 14.1, 28.9
//! expect: run
//! stdout: 690
//! issue: 9721
//! notes: Harvested from the #9721 review (r43-rev-c186-9721, q3_ext_bound_Head). Each s is "v" followed
//!   by j, so its length is 2, 3 or 4 characters for j in 0..9, 10..99, 100..199: 20 + 270 + 400 =
//!   690 over 200 iterations. A control: the member belongs to a generic extension block, which the
//!   spec's last sentence of the paragraph covers.
module Conf;

extension Array<T>
  public method Head(): T => this[0];
end;

public class Program
  public static method Main()
    var t := 0;
    for var j in 0..<200 do
      var s := "v" + j.ToString();
      var a: Array<string> := [s, s];
      var hd: () -> string := a.Head;
      var r3 := hd();
      t := t + r3.Length;
    end;
    Console.WriteLine(t);
  end Main;
end Program;
