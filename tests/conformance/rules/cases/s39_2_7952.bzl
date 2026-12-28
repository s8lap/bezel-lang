//! case: s39_2_7952
//! doc: spec
//! section: 39.2
//! title: an object may not be stored in its own owned field
//! rule: `x.Next := x;`, at an `owned` field, an owning slot or a `set(owned)` property, stores
//!   `x` through a borrow of `x` and is rejected
//! cites: 39.2, 38.1
//! expect: reject
//! diagnostic: borrow
//! issue: 11617
module Conf;

public class Node
  public owned Next: Node? := null;
end Node;

public class Program
  public static method Main()
    var x := new Node();
    x.Next := x;
    Console.WriteLine("end");
  end Main;
end Program;
