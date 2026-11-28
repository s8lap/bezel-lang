//! case: s7_7_9730
//! doc: spec
//! section: 7.7
//! title: an Encoding? through a parameter and return is non-null for UTF8; ?? takes the right only for null
//! rule: `a ?? b` returns `a` if non-null, else `b`.
//! cites: 7.1, 7.7
//! expect: run
//! output: 5
//!   10
//! notes: Harvested from the #9797 review (r43-rev-c232-9797, probe p02_encoding_first). UTF8 is
//!   the first Encoding tag, so a carrier that reads payload 0 as null would take the UTF16
//!   right operand for `present` (10, not 5). `present` holds UTF8 and its ASCII text "hello"
//!   is 5 bytes in UTF-8; `absent` is null so the right operand UTF16 applies, 2 bytes per
//!   code point, 10.
module Conf;
import System.Text;

public class Program
  static method Id(e: Encoding?): Encoding?
    return e;
  end Id;

  public static method Main(): int
    var e: Encoding? := Encoding.UTF8;
    var present: Encoding? := Id(e);
    var n: Encoding? := null;
    var absent: Encoding? := Id(n);
    var a := present ?? Encoding.UTF16;
    var b := absent ?? Encoding.UTF16;
    Console.WriteLine(a.GetByteCount("hello"));
    Console.WriteLine(b.GetByteCount("hello"));
    return 0;
  end Main;
end Program;
