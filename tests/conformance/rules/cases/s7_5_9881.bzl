//! case: s7_5_9881
//! doc: spec
//! section: 7.5
//! title: ?. on an Encoding? receiver performs GetBytes when non-null and answers null when null
//! rule: `x?.M` returns null if `x` is null; otherwise it performs the access.
//! cites: 7.5, stdlib 3.2
//! expect: run
//! output: 3
//!   -1
//! notes: Harvested from the #9812 review (r43-rev-c247-9812, probes q2_members and r5_nc_getbytes_using).
//!   GetString is left out (#9831) and so is any undeclared member through ?. (#9256). stdlib 3.2:
//!   GetBytes(s) returns the string's bytes, so "abc" is 3 bytes in UTF-8; the null receiver yields
//!   the -1 default.
module Conf;
import System.Text;

public class Program
  public static method Main(): int
    var enc: Encoding := Encoding.UTF8;
    var ye: Encoding? := enc;
    var ne: Encoding? := null;
    using var a: Array<byte>? := ye?.GetBytes("abc");
    using var b: Array<byte>? := ne?.GetBytes("abc");
    Console.WriteLine((a?.Count ?? -1).ToString());
    Console.WriteLine((b?.Count ?? -1).ToString());
    return 0;
  end Main;
end Program;
