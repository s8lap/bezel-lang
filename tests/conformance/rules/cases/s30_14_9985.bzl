//! case: s30_14_9985
//! doc: spec
//! section: 30.14
//! title: two fields of one sendable choice type keep a recursive class sendable
//! rule: Mutually-recursive owned references among sendable classes are admitted;
//!   the property is evaluated coinductively (assume the types under test
//!   sendable, then check the rules).
//! cites: 30.14, 35.12
//! expect: run
//! output: 7
//! notes: Trace: Ch holds a record of int or an int; Node has an owned Node? field.
module Conf;
import System;
public record R(N: int);
public choice Ch
  A(V: R), B(W: int);
end Ch;
public sealed class Node
  public property V: Ch := Ch.B(1);
  public property W: Ch := Ch.B(1);
  private owned _n: Node? := null;
end Node;
public class S<T> where T: sendable
  public static method Ok(): int => 7;
end S;
public class P
  public static method Main(): int
    Console.WriteLine(S<Node>.Ok());
    return 0;
  end Main;
end P;
