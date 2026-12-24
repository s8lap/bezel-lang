//! case: s12_1_8603
//! doc: spec
//! section: 12.1
//! title: a built-in base's method overridden at another return type is refused
//! rule: Visibility, return type, parameter types, and parameter modifiers
//!   must match the base member exactly, with one allowance: an override may
//!   declare a parameter as `T?` where the overridden member declares `T` …
//!   public abstract method Read(buffer: Array<byte>, offset: int, count:
//!   int): int;
//! cites: 12.1, 7.1
//! expect: reject
//! diagnostic: return type
//! notes: rvm-11327 review, probes/i_stream_read_wrong_return.
//!   The base declares `public abstract method Read(buffer: Array<byte>,
//!   offset: int, count: int): int;` (stdlib §7.1) — the return type must be
//!   `int`.
module M;
import System;
import System.IO;
public class Program
  public static method Main(): int
    return 0;
  end Main;
end Program;
public abstract class S: Stream
  public override method Read(buffer: Array<byte>, offset: int, count: int): string => "";
end S;
