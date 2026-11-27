//! case: s9_4_9751
//! doc: spec
//! section: 9.4
//! title: a closure formed in a record method dies before the receiver, which stays readable
//! rule: captures the fixed receiver value by copy, taken at the closure's formation into its heap
//!   capture cell
//! cites: 9.4, 27.5
//! expect: run
//! stdout: 8600
module Conf;

public record N(Name: string, Age: int)
  public method Outer(): () -> string => lambda() => $"{Name}:{Age}";
end N;

public class Program
  public static method Main()
    var total := 0;
    for var i in 0 ..< 200 do
      var n := new N("p" + (i + 1000).ToString(), 30);
      do
        var f := n.Outer();
        total := total + f().Length;
      end;
      total := total + n.Name.Length + n.Age;
    end for;
    Console.WriteLine(total);
  end Main;
end Program;
