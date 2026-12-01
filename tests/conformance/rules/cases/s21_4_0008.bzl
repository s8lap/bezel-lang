//! case: s21_4_0008
//! doc: spec
//! section: 21.4
//! title: unsigned and small-integer elements widen into the annotation with their value preserved
//! rule: An optional type annotation must match or be implicitly convertible from the
//!   source's element type
//! cites: 21.4, 5.1
//! expect: run
//! output: 4000000000
//!   4000000000
//!   200
//!   200
//!   -5
//!   60000
//!   True
//! notes: Harvested from the #9934 review (rev-c05-9934, probe for_annot_unsigned_and_small_int_widening;
//!   the floating prints are replaced by a comparison, whose rendering the documents pin). 5.1 table:
//!   uint converts to long and to ulong; byte to int and to uint; sbyte to long; ushort to int. The
//!   converted value is the element's value: uint 4000000000 as long and as ulong prints 4000000000 (a sign
//!   extension would print a negative number); byte 200 as int and as uint prints 200; sbyte -5 as long
//!   prints -5; ushort 60000 as int prints 60000. The last line is the double annotation over uint:
//!   4000000000.0 = x holds for the single element.
module Conf;

public class Program
  public static method Main()
    var a := new Array<uint>();
    a.Add(4000000000u);
    for var x: long in a do Console.WriteLine(x); end for;
    for var x: ulong in a do Console.WriteLine(x); end for;
    var c := new Array<byte>();
    c.Add(byte(200));
    for var x: int in c do Console.WriteLine(x); end for;
    for var x: uint in c do Console.WriteLine(x); end for;
    var s := new Array<sbyte>();
    s.Add(sbyte(-5));
    for var x: long in s do Console.WriteLine(x); end for;
    var sh := new Array<ushort>();
    sh.Add(ushort(60000));
    for var x: int in sh do Console.WriteLine(x); end for;
    for var x: double in a do Console.WriteLine(x = 4000000000.0); end for;
  end Main;
end Program;
