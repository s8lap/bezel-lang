//! case: s9_4_9948
//! doc: spec
//! section: 9.4
//! title: closures over generic record receivers are called after the receiver local is out of scope
//! rule: captures the fixed receiver value by copy, taken at the closure's formation into its heap
//!   capture cell
//! cites: 9.4, 27.3, 14.1, 27.5
//! expect: run
//! output: 5000000000
//!   1
//!   31
//!   31
//!   abc
//!   abc
//! notes: Harvested from the #9611 review (r43-rev-c140-9611, later). The receiver of a record member
//!   is a fixed value; the lambda that names `this` captures a copy of it (9.4), whose type is the
//!   generic record at its instance, so the call of the returned lambda yields the same field values.
//!   The copy lives in the closure's heap capture cell, so the closure formed in Make is called after b
//!   is out of scope: 5 * 1000000000 = 5000000000; the second line is 1; SelfV reads the copy's V (31);
//!   the nested closure returns the copy (31); the string receiver's nested closure is called twice and
//!   yields abc both times.
module Conf;

public record Box<T>(V: T)
  public method Self(): () -> Box<T> => lambda() => this;
  public method SelfV(): () -> T => lambda() => this.V;
  public method Nest(): () -> () -> Box<T> => lambda() => lambda() => this;
end Box;

public class Program
  public static method Make(n: int): () -> Box<long>
    var b := new Box<long>(n * 1000000000L);
    return b.Self();
  end Make;

  public static method Main()
    var h := Make(5);
    var junk := new Box<long>(1L);
    var j2 := junk.Self();
    Console.WriteLine(h().V);
    Console.WriteLine(j2().V);
    var b := new Box<long>(31L);
    Console.WriteLine(b.SelfV()());
    Console.WriteLine(b.Nest()()().V);
    var s := new Box<string>("abc");
    var f := s.Nest();
    var g := f();
    Console.WriteLine(g().V);
    Console.WriteLine(g().V);
  end Main;
end Program;
