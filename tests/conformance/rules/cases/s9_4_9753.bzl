//! case: s9_4_9753
//! doc: spec
//! section: 9.4
//! title: a closure returned over a local record receiver reads its copy after the callee returns
//! rule: captures the fixed receiver value by copy, taken at the closure's formation into its heap
//!   capture cell
//! cites: 9.4, 27.6
//! expect: run
//! stdout: 4580
module Conf;

public record N(Name: string, Other: string, Age: int)
  public method Outer(): () -> string => lambda() => $"{Name}/{Other}/{Age}";
end N;

public class Program
  public static method Make(i: int): () -> string
    var n := new N("p" + (i + 1000).ToString(), "o" + i.ToString(), 7);
    return n.Outer();
  end Make;

  public static method Main()
    var total := 0;
    for var i in 0 ..< 200 do
      var f := Program.Make(i);
      total := total + f().Length;
      var g := f;
      total := total + g().Length;
    end for;
    Console.WriteLine(total);
  end Main;
end Program;
