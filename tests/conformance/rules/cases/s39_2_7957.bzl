//! case: s39_2_7957
//! doc: spec
//! section: 39.2
//! title: a value may not be moved from a field into a field of its own
//! rule: as in `x.F!.F := move x.F;`: the value would end up in a field of its own
//! cites: 39.2, 38.4
//! expect: reject
//! diagnostic: borrow
//! issue: 11617
module Conf;

public class Node
  public owned F: Node? := null;
end Node;

public class Program
  public static method Main()
    using var x := new Node();
    x.F := new Node();
    x.F!.F := move x.F;
    Console.WriteLine("end");
  end Main;
end Program;
