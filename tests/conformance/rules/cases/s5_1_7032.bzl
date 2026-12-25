//! case: s5_1_7032
//! doc: spec
//! section: 5.1
//! title: a constant narrows to the operator's element type
//! rule: A candidate is applicable at the position when its parameter type, after
//!   substitution, is a target the literal can have: ... and every element expression
//!   is applicable at the target's element type ... An expression of integer type that
//!   is a compile-time constant (§17.14) implicitly converts to any integer type whose range
//!   contains its value
//! cites: 5.1, 22.6, 15.4
//! expect: run
//! output: 200\nyes
//! issue: 11319
//! notes: Harvested from the #11319 review's corpus-candidates
//!   (op_byte_narrow). The literal is typed at the candidate's parameter type,
//!   `Array<byte>`, and each element constant is checked at the element type;
//!   200 is inside `byte`'s range, so it narrows to `byte` and the operator
//!   reads it.
module Conf;
import System;
import System.Collections.Generic;
public record Bag(X: int)
  public static method operator =(a: Bag, b: Array<byte>): bool
    Console.WriteLine(b[2].ToString());
    return true;
  end operator =;
  public static method operator <>(a: Bag, b: Array<byte>): bool => false;
end Bag;
public class Program
  public static method Main(): int
    var b := new Bag(1);
    if b = [1, 2, 200] then Console.WriteLine("yes"); end if;
    return 0;
  end Main;
end Program;
