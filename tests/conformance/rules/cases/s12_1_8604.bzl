//! case: s12_1_8604
//! doc: spec
//! section: 12.1
//! title: a built-in base's method overridden at another parameter type is refused
//! rule: Visibility, return type, parameter types, and parameter modifiers
//!   must match the base member exactly, with one allowance: an override may
//!   declare a parameter as `T?` where the overridden member declares `T` …
//!   public abstract method Seek(offset: long, origin: SeekOrigin): long;
//! cites: 12.1, 7.1
//! expect: reject
//! diagnostic: parameter types
//! notes: rvm-11327 review, probes/i_stream_seek_wrong_origin.
//!   The base declares `public abstract method Seek(offset: long, origin:
//!   SeekOrigin): long;` (stdlib §7.1) — the parameter types are `long` and
//!   `SeekOrigin`.
module M;
import System;
import System.IO;
public class Program
  public static method Main(): int
    return 0;
  end Main;
end Program;
public abstract class S: Stream
  public override method Seek(offset: long, origin: int): long => 0L;
end S;
