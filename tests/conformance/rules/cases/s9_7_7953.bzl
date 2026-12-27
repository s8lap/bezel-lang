//! case: s9_7_7953
//! doc: spec
//! section: 9.7
//! title: a record that holds a span may be built from a fresh span over a named array
//! rule: An argument that is itself a value that holds borrows is judged by the borrows it
//!   carries.
//! cites: 9.7, 36.5
//! expect: run
//! output: 5
//! issue: 11615
module Conf;

public record Window(S: ArraySpan<int>);

public class Program
  public static method Main()
    using var xs: Array<int> := [4, 5];
    var w := new Window(xs.AsSpan());
    Console.WriteLine(w.S[1]);
  end Main;
end Program;
