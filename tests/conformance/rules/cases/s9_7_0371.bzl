//! case: s9_7_0371
//! doc: spec
//! section: 9.7
//! title: a record carrying a parameter's borrow may not be stored in a field's collection by an `=>` body
//! rule: a store into a collection that is a field, is reachable from one, is held by a parameter that is
//!   not `owned` or reached through one
//! cites: 9.7, 28.11
//! expect: reject
//! diagnostic: borrow
//! issue: 11180
module Conf;

public sealed class Node(id: int)
  public property Id: int => id;
end Node;

public record Entry(Node: Node, Cost: int);

public sealed class Frontier
  private owned _open: Array<Entry> := [];
  public method Push(n: Node, cost: int) => _open.Add(new Entry(n, cost));
end Frontier;
