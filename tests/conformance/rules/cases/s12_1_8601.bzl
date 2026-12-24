//! case: s12_1_8601
//! doc: spec
//! section: 12.1
//! title: a built-in base's property overridden at another property type is refused
//! rule: Visibility, return type, parameter types, and parameter modifiers
//!   must match the base member exactly, with one allowance: an override may
//!   declare a parameter as `T?` where the overridden member declares `T` …
//!   public abstract readonly property CanRead: bool;
//! cites: 12.1, 7.1
//! expect: reject
//! diagnostic: property type
//! notes: rvm-11327 review, probes/i_stream_canread_string; the axis #11327
//!   enforces on a built-in base.
//!   The base declares `public abstract readonly property CanRead: bool;`
//!   (stdlib §7.1) — the property type must be `bool`.
module M;
import System;
import System.IO;
public class Program
  public static method Main(): int
    return 0;
  end Main;
end Program;
public abstract class S: Stream
  public override property CanRead: string => "x";
end S;
