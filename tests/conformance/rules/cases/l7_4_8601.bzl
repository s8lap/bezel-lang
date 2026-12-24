//! case: l7_4_8601
//! doc: stdlib
//! section: 7.4
//! title: the per-type Write overload of TextWriter is a fixed base implementation and not an override point
//! rule: per-type Write/WriteLine overloads for bool and the numeric … base
//!   implementations over the abstract Write(string) … Visibility, return
//!   type, parameter types, and parameter modifiers must match the base
//!   member exactly, with one allowance: an override may declare a parameter
//!   as `T?` where the overridden member declares `T`
//! cites: 7.4, 12.1
//! expect: reject
//! diagnostic: base member
//! notes: rvm-11327 review, probes/i_textwriter_write_int_param. `TextWriter`'s
//!   abstract override points are `Write(value: string)`, `Write(value: char)`
//!   and `Flush()`; the per-type `Write(int)` is a fixed base implementation
//!   over the abstract `Write(string)`, so a subclass that declares
//!   `override Write(value: int)` matches no override point.
module M;
import System;
import System.IO;
public class Program
  public static method Main(): int
    return 0;
  end Main;
end Program;
public abstract class W: TextWriter
  public override method Write(value: int)
  end Write;
end W;
