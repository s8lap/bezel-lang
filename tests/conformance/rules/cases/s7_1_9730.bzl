//! case: s7_1_9730
//! doc: spec
//! section: 7.1
//! title: each standard Encoding converts to Encoding? and returns through it non-null; null stays null
//! rule: A non-nullable reference type implicitly converts to its nullable form.
//! cites: 7.1, 7.7
//! expect: run
//! output: 0 5 T
//!   1 10 T
//!   2 20 T
//!   3 5 T
//!   4 -1 F
//!   field 5
//! notes: Harvested from the #9797 review (r43-rev-c232-9797, probe p07_enc_all, without its last
//!   `?.` line, which is #9812; the unwrap goes through `??`). Pick returns UTF8, UTF16,
//!   UTF32, ASCII, null through an Encoding? return. "hello" is 5 code points: 5 bytes in
//!   UTF-8 and ASCII, 10 in UTF-16, 20 in UTF-32.
module Conf;
import System.Text;

public class Holder
  public e: Encoding? := null;
end Holder;

public class Program
  static method Pick(i: int, none: Encoding?): Encoding?
    if i = 0 then return Encoding.UTF8; end;
    if i = 1 then return Encoding.UTF16; end;
    if i = 2 then return Encoding.UTF32; end;
    if i = 3 then return Encoding.ASCII; end;
    return none;
  end Pick;

  static method Flag(present: bool): string
    if present then return "T"; end;
    return "F";
  end Flag;

  static method Len(e: Encoding?): int
    if e = null then return -1; end;
    return (e ?? Encoding.ASCII).GetByteCount("hello");
  end Len;

  public static method Main(): int
    for var i in 0 ..< 5 do
      var e: Encoding? := Pick(i, null);
      Console.WriteLine(i.ToString() + " " + Len(e).ToString() + " " + Flag(e <> null));
    end for;
    var h := new Holder();
    h.e := Encoding.UTF8;
    Console.WriteLine("field " + Len(h.e).ToString());
    return 0;
  end Main;
end Program;
