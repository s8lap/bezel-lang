//! case: s14_5_7035
//! doc: spec
//! section: 14.5
//! title: a collection literal at a generic operator's operand is checked against the substituted signature
//! rule: An argument that contributed no binding — a bare `null`, a collection literal,
//!   and the default value of an omitted optional parameter — neither blocks inference
//!   nor escapes the check: it is checked at the §22.6 applicability check against the
//!   substituted signature, like any other argument
//! cites: 14.5, 22.6, 15.4
//! expect: run
//! output: 2\n1
//! issue: 11319
//! notes: Harvested from the #11319 review's corpus-candidates
//!   (op_generic_target). The record is generic, so the operator's parameter
//!   type is `Array<T>` substituted at the instantiation; the literal is
//!   checked against that substituted signature, and its constants narrow to
//!   the substituted element type.
module Conf;
import System;
import System.Collections.Generic;
public record Box<T>(X: T)
  public static method operator +(a: Box<T>, b: Array<T>): int => b.Count;
end Box;
public class Program
  public static method Main(): int
    var b := new Box<byte>(1);
    Console.WriteLine((b + [1, 2]).ToString());
    var c := new Box<string>("a");
    Console.WriteLine((c + ["x"]).ToString());
    return 0;
  end Main;
end Program;
