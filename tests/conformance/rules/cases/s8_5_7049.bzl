//! case: s8_5_7049
//! doc: spec
//! section: 8.5
//! title: a built-in positional record with five components renders all of them
//! rule: For positional records: a representation of fields, e.g.
//!   `"Point(X: 10, Y: 20)"`. ... The defaults above are generated for every type of
//!   the applicable kind, wherever declared — user modules and the standard library
//!   alike.
//!   `ToString` formatted as `"TypeName(Field1: value1, Field2: value2)"` (§9.1)
//!   ... Each component renders as its own `ToString` renders it
//!   ... a `bool` renders as `True` or `False` (stdlib §9, the primitive
//!   type members' `ToString()`)
//! cites: 8.5, 9.1, stdlib 2.15, stdlib 9
//! expect: run
//! output: JsonOptions(Indented: True, IndentWidth: 2, AllowTrailingCommas: False, IgnoreUnknownFields: True, MaxDepth: 5)
//! notes: Harvested from the #11371 review's corpus-candidates
//!   (p13_jsonoptions_four_spellings). The standard library declares
//!   `JsonOptions(Indented: bool, IndentWidth: int, AllowTrailingCommas: bool,
//!   IgnoreUnknownFields: bool, MaxDepth: int)` as a positional record, so the
//!   positional-record default lists its five components in declaration order; a
//!   bool renders as `True`/`False` and an int as its digits.
module Conf;
import System;
import System.Collections.Generic;
import System.Serialization;
public class Program
  public static method Main(): int
    var r := new JsonOptions(true, 2, false, true, 5);
    Console.WriteLine(r.ToString());
    return 0;
  end Main;
end Program;
