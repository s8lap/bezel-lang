//! case: s5_1_9941
//! doc: spec
//! section: 5.1
//! title: a standard-library class converts by identity, through var and a generic T, and to Object
//! rule: **identity**: every type converts to itself;
//! cites: 5.1, 14.5, 8.6
//! expect: run
//! output: hi
//! issue: 10024
//! notes: Harvested from the #10024 review (rev-c20 and the producer's probe a_builtin_type_admitting;
//!   written fresh from 5.1). Admitting twin of s5_1_9936 to s5_1_9940: the conversions 5.1 does
//!   grant a standard-library class (Encoding, stdlib 3.2; TextWriter, stdlib 7.4) stay admitted
//!   once the class-to-primitive refusals are in force: identity, `var` inference, a generic
//!   identity method at the class, and any type to Object.
module Conf;
// trace: e2 is e (identity); Id(e2) infers T := Encoding and returns it; the Object locals take
// trace: each class by the "any type to Object" row; w2 is the console writer, so "hi" prints
import System.IO;

public class Program
  public static method Id<T>(x: T): T
    return x;
  end Id;

  public static method Main()
    var e: Encoding := Encoding.UTF8;
    var e2: Encoding := e;
    var e3 := Id(e2);
    var o: Object := e3;
    var w: TextWriter := Console.Out;
    var w2 := w;
    var wo: Object := w2;
    w2.WriteLine("hi");
  end Main;
end Program;
