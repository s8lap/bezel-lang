//! case: s8_5_7048
//! doc: spec
//! section: 8.5
//! title: a built-in positional record renders its declared components
//! rule: For positional records: a representation of fields, e.g.
//!   `"Point(X: 10, Y: 20)"`. ... The defaults above are generated for every type of
//!   the applicable kind, wherever declared — user modules and the standard library
//!   alike.
//!   `ToString` formatted as `"TypeName(Field1: value1, Field2: value2)"` (§9.1)
//!   ... Each component renders as its own `ToString` renders it
//! cites: 8.5, 9.1, 31.4
//! expect: run
//! output: ExceptionInfo(TypeName: T, Message: M, StackTrace: S)
//! notes: Harvested from the #11371 review's corpus-candidates
//!   (p01_einfo_four_spellings). The standard library declares
//!   `ExceptionInfo(TypeName: string, Message: string, StackTrace: string)` as a
//!   positional record, so the positional-record default applies: the head is the
//!   type's own unqualified name and each declared component is listed in
//!   declaration order, each rendering as its own `ToString` renders it — a
//!   string's rendering is the text itself.
module Conf;
import System;
import System.Collections.Generic;
import System.Serialization;
public class Program
  public static method Main(): int
    var r := new ExceptionInfo("T", "M", "S");
    Console.WriteLine(r.ToString());
    return 0;
  end Main;
end Program;
