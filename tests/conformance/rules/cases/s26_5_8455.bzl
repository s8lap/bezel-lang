//! case: s26_5_8455
//! doc: spec
//! section: 26.5
//! title: an extension on IEnumerable<T> reaches Range receivers over long, byte, char, ulong and short
//! rule: When an extension block is declared on a generic type (e.g. `extension IEnumerable<T>`), the block-level type parameter is inferred from the receiver's type
//! cites: 16.3, 26.4
//! expect: run
//! output: 5
//!   6
//!   5
//!   3
//!   3
//! issue: 8536
//! notes: Harvested from the rev-m38 review, rewritten to count rather than add so the block-level T needs no arithmetic bound (spec 26.4 reads each block member as a generic method). Range<T> implements IEnumerable<T> (spec 16.3). The block-level T is inferred as each integer element type or char.
module Conf;
// trace: Range<long> 1..5 yields 5 values. Range<byte> 250..255 inclusive yields 6 values (the last value 255 is in byte's range, spec 16.3). Range<char> 'a'..'e' yields a b c d e, 5. Range<ulong> 1..3 yields 3. Range<short> 1..3 yields 3.
extension IEnumerable<T>
  public method Cnt(): int
    var n := 0;
    for var x in this do n := n + 1; end for;
    return n;
  end Cnt;
end;
public class C
  public static method Main(): int
    var a: Range<long> := 1L..5L;
    Console.WriteLine(a.Cnt());
    var b: Range<byte> := byte(250)..byte(255);
    Console.WriteLine(b.Cnt());
    var c: Range<char> := 'a'..'e';
    Console.WriteLine(c.Cnt());
    var d: Range<ulong> := ulong(1)..ulong(3);
    Console.WriteLine(d.Cnt());
    var e: Range<short> := short(1)..short(3);
    Console.WriteLine(e.Cnt());
    return 0;
  end Main;
end C;
