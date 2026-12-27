//! case: s39_4_7960
//! doc: spec
//! section: 39.4
//! title: a loop over a filtered Split runs
//! rule: In `for var w in line.Split(' ').Where(p) do` the query holds the array, and both are
//!   disposed when the loop ends.
//! cites: 39.4, 37.6
//! expect: run
//! output: a
//!   b
//!   c
//! issue: 11616
module Conf;

public class Program
  public static method Main()
    var line := "a  b c";
    for var w in line.Split(' ').Where(lambda(s) => s.Length > 0) do
      Console.WriteLine(w);
    end for;
  end Main;
end Program;
