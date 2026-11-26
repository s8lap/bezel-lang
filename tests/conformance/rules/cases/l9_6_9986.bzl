//! case: l9_6_9986
//! doc: stdlib
//! section: 9.6
//! title: a string-typed slot is assignable and a string's IsAscii and char reads stay admitted
//! rule: public pure readonly property IsAscii: bool;
//! cites: 9.6, 23.3
//! expect: run
//! stdout: wqqTrue
//! notes: Harvested from the #9402 review (r43-rev-m174-9402, a1_twins and w05 string reads). Admitting twin
//!   of l9_6_9983/9984: writing the array SLOT (a[0] := "w") is the Array's writable indexer; only the
//!   member of the string itself is read-only. s = "wq"; s[1] is 'q'; s.IsAscii is True (every code point
//!   < 128): prints wq + q + True.
module Conf;
import System.Collections;

public class Program
  public static method Main(): int
    var a: Array<string> := ["p", "q"];
    a[0] := "w";
    var s: string := a[0] + a[1];
    Console.WriteLine(s + s[1].ToString() + s.IsAscii.ToString());
    return 0;
  end Main;
end Program;
