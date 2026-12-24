//! case: s12_1_8606
//! doc: spec
//! section: 12.1
//! title: a built-in base's string property overridden at another type is refused
//! rule: Visibility, return type, parameter types, and parameter modifiers
//!   must match the base member exactly, with one allowance: an override may
//!   declare a parameter as `T?` where the overridden member declares `T` …
//!   public abstract readonly property Name: string;
//! cites: 12.1, 3.2
//! expect: reject
//! diagnostic: property type
//! notes: rvm-11327 review, probes/i_encoding_name_int.
//!   The base declares `public abstract readonly property Name: string;`
//!   (stdlib §3.2, `Encoding`) — the property type must be `string`.
module M;
import System;
import System.Text;
public class Program
  public static method Main(): int
    return 0;
  end Main;
end Program;
public abstract class E: Encoding
  public override property Name: int => 0;
end E;
