//! case: s12_1_8605
//! doc: spec
//! section: 12.1
//! title: a built-in base's nullable return narrowed by the override is refused
//! rule: Visibility, return type, parameter types, and parameter modifiers
//!   must match the base member exactly, with one allowance: an override may
//!   declare a parameter as `T?` where the overridden member declares `T` …
//!   public abstract method ReadLine(): string?;
//! cites: 12.1, 7.4
//! expect: reject
//! diagnostic: return type
//! notes: rvm-11327 review, probes/i_textreader_readline_nonnullable.
//!   The base declares `public abstract method ReadLine(): string?;` (stdlib
//!   §7.4) — the return type is the nullable `string?`.
module M;
import System;
import System.IO;
public class Program
  public static method Main(): int
    return 0;
  end Main;
end Program;
public abstract class R: TextReader
  public override method ReadLine(): string => "x";
end R;
