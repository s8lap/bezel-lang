//! case: s35_1_9990
//! doc: spec
//! section: 35.1
//! title: a generic choice with itself as payload is refused under a sendable bound
//! rule: a value type cannot contain itself
//! cites: 35.1
//! expect: reject
//! diagnostic: cannot recursively contain itself by value
//! notes: Trace: Node<T> has a payload of type Node<T>.
module Conf;
import System;
public choice Node<T>
  Next(V: Node<T>), Value(V: T);
end Node;
public class S<T> where T: sendable
  public static method Ok(): int => 7;
end S;
public class P
  public static method Main(): int
    Console.WriteLine(S<Node<int>>.Ok());
    return 0;
  end Main;
end P;
