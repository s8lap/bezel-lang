//! case: s16_4_6465
//! doc: spec
//! section: 16.4
//! title: a computed zero Step in a with raises over every integer element type and char
//! rule: A step of zero is rejected at construction: a literal (or constant-folded)
//!   step of zero is a compile error at the range expression, and evaluating a
//!   range expression whose computed step is zero raises `OverflowException` at
//!   the expression. A `with` over a range
//!   ([§9.5](#sec-non-destructive-update-with)) makes the same check on a `Step`
//!   it replaces
//! cites: 9.5, 16.3, 14.1
//! expect: run
//! output: sbyte OVF; -3 5
//!   byte OVF; -3 5
//!   short OVF; -3 5
//!   ushort OVF; -3 5
//!   int OVF; -3 5
//!   uint OVF; -3 5
//!   long OVF; -3 5
//!   ulong OVF; -3 5
//!   char OVF; -3 5
//!   open OVF
//!   5
//!   2 20 False
//! notes: rv-10870 p/wtypes
module Conf;
import System;
public class Program
  private static method Lz(): long => 0;
  private static method Chk<T>(r: Range<T>, n: string)
    try
      var t := r with(Step := Lz());
      Console.WriteLine($"{n} made {t.Step}");
    catch
      var x: OverflowException => Console.Write($"{n} OVF; ");
    end try;
    var u := r with(Step := -3L);
    Console.Write($"{u.Step} ");
    var c := 0;
    for var q in r with(Step := 2) do c += 1; end for;
    Console.WriteLine($"{c}");
  end Chk;
  public static method Main(): int
    var a: sbyte := 1; var a2: sbyte := 9; Chk<sbyte>(a..a2, "sbyte");
    var b: byte := 1; var b2: byte := 9; Chk<byte>(b..b2, "byte");
    var c: short := 1; var c2: short := 9; Chk<short>(c..c2, "short");
    var d: ushort := 1; var d2: ushort := 9; Chk<ushort>(d..d2, "ushort");
    Chk<int>(1..9, "int"); Chk<uint>(1U..9U, "uint"); Chk<long>(1L..9L, "long"); Chk<ulong>(1UL..9UL, "ulong");
    Chk<char>('a'..'i', "char");
    var o := 3..;
    try var t := o with(Step := Lz()); Console.WriteLine("made"); catch var x: OverflowException => Console.WriteLine("open OVF"); end try;
    Console.WriteLine($"{(o with(Step := 5)).Step}");
    var chain := (0..10) with(Step := 2) with(End := 20) with(IsEndInclusive := false);
    Console.WriteLine($"{chain.Step} {chain.End} {chain.IsEndInclusive}");
    return 0;
  end Main;
end Program;
